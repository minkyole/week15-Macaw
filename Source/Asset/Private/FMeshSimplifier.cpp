/**
 * @file FMeshSimplifier.cpp
 * @brief 정점 버퍼를 그대로 두고 인덱스만 줄여 메시 LOD를 만드는 이차 오차(QEM) 단순화입니다.
 * @ingroup Asset
 */

#include "Asset/FMeshSimplifier.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace Asset {

    namespace {
        /**
         * @brief 평면까지 거리 제곱의 합을 점 하나로 평가하는 대칭 4×4 행렬(Garland-Heckbert QEM)입니다.
         */
        struct FQuadric {
            double mXX{}, mXY{}, mXZ{}, mXW{}, mYY{}, mYZ{}, mYW{}, mZZ{}, mZW{}, mWW{};

            double mWeight{}; ///< 더한 평면들의 면적 합이며 오차를 거리 제곱으로 되돌릴 때 나눕니다.

            void AddPlane(double A, double B, double C, double D, double Weight) {
                mXX += Weight * A * A;
                mXY += Weight * A * B;
                mXZ += Weight * A * C;
                mXW += Weight * A * D;
                mYY += Weight * B * B;
                mYZ += Weight * B * C;
                mYW += Weight * B * D;
                mZZ += Weight * C * C;
                mZW += Weight * C * D;
                mWW += Weight * D * D;
                mWeight += Weight;
            }

            void Add(const FQuadric& Other) {
                mXX += Other.mXX;
                mXY += Other.mXY;
                mXZ += Other.mXZ;
                mXW += Other.mXW;
                mYY += Other.mYY;
                mYZ += Other.mYZ;
                mYW += Other.mYW;
                mZZ += Other.mZZ;
                mZW += Other.mZW;
                mWW += Other.mWW;
                mWeight += Other.mWeight;
            }

            /** @brief 점 P에서 면적 가중 평면 거리 제곱의 합을 계산합니다. */
            double Evaluate(const Core::TStaticArray<float, 3>& P) const {
                const double X{P[0]}, Y{P[1]}, Z{P[2]};

                return mXX * X * X + 2.0 * mXY * X * Y + 2.0 * mXZ * X * Z + 2.0 * mXW * X + mYY * Y * Y + 2.0 * mYZ * Y * Z + 2.0 * mYW * Y + mZZ * Z * Z + 2.0 * mZW * Z + mWW;
            }
        };

        struct FCandidate {
            float mCost{}; ///< 합친 이차식을 면적 합으로 나눈 평균 거리 제곱이며, 음이 아니므로 비트 그대로 정렬 키가 됩니다.

            Uint32 mFrom{};

            Uint32 mTo{};
        };

        struct FVector3d {
            double X{}, Y{}, Z{};
        };

        FVector3d Subtract(const Core::TStaticArray<float, 3>& A, const Core::TStaticArray<float, 3>& B) {
            return {double{A[0]} - B[0], double{A[1]} - B[1], double{A[2]} - B[2]};
        }

        FVector3d Cross(const FVector3d& A, const FVector3d& B) {
            return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
        }

        double Dot(const FVector3d& A, const FVector3d& B) {
            return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
        }

        /**
         * @brief 두 정점의 본 영향 차이를 L1 거리(0~2)로 계산합니다.
         */
        float InfluenceDistance(const Asset::FVertexInfluence& A, const Asset::FVertexInfluence& B) {
            Core::TStaticArray<Uint32, 8> Bones{};
            Core::TStaticArray<float, 8> Weights{};
            Index_t Count{};

            const auto Accumulate{[&](const Asset::FVertexInfluence& Influence, float Sign) {
                for (Index_t Slot{}; Slot < 4; ++Slot) {
                    if (Influence.mWeights[Slot] == 0.0f) {
                        continue;
                    }

                    Index_t Found{Count};

                    for (Index_t Index{}; Index < Count; ++Index) {
                        if (Bones[Index] == Influence.mBones[Slot]) {
                            Found = Index;

                            break;
                        }
                    }

                    if (Found == Count) {
                        Bones[Count] = Influence.mBones[Slot];
                        Weights[Count] = 0.0f;
                        ++Count;
                    }

                    Weights[Found] += Sign * Influence.mWeights[Slot];
                }
            }};

            Accumulate(A, 1.0f);
            Accumulate(B, -1.0f);

            float Distance{};

            for (Index_t Index{}; Index < Count; ++Index) {
                Distance += std::abs(Weights[Index]);
            }

            return Distance;
        }

        /**
         * @brief 후보를 비용 오름차순으로 정렬합니다.
         * @details 음이 아닌 float는 비트를 부호 없는 정수로 읽어도 순서가 같으므로 11비트씩 세 번 자릿수 정렬(LSD radix)합니다. 비교 정렬보다 후보 수에 선형입니다.
         */
        void SortCandidates(Core::TArray<FCandidate>& Candidates, Core::TArray<FCandidate>& Scratch) {
            constexpr Uint32 Bits{11};
            constexpr Uint32 Buckets{1u << Bits};

            Scratch.resize(Candidates.size());
            Core::TArray<FCandidate>* Source{&Candidates};
            Core::TArray<FCandidate>* Target{&Scratch};

            for (Uint32 Shift{}; Shift < 32; Shift += Bits) {
                Core::TStaticArray<Uint32, Buckets> Offsets{};

                for (const FCandidate& Candidate : *Source) {
                    ++Offsets[(std::bit_cast<Uint32>(Candidate.mCost) >> Shift) & (Buckets - 1)];
                }

                Uint32 Sum{};

                for (Uint32& Offset : Offsets) {
                    const Uint32 Count{Offset};
                    Offset = Sum;
                    Sum += Count;
                }

                for (const FCandidate& Candidate : *Source) {
                    (*Target)[Offsets[(std::bit_cast<Uint32>(Candidate.mCost) >> Shift) & (Buckets - 1)]++] = Candidate;
                }

                std::swap(Source, Target);
            }

            // 세 번 바꿔 결과가 Scratch에 있으므로 원래 배열과 맞바꿉니다.
            if (Source != &Candidates) {
                Candidates.swap(Scratch);
            }
        }

        /**
         * @brief 이 값보다 본 영향이 많이 다르면 관절 주변이 포즈에 따라 어긋나므로 합치지 않습니다.
         */
        constexpr float MaxInfluenceDistance{0.5f};
    }

    /**
     * @brief 한 정점을 이웃 정점으로 옮겨 붙이는 방식으로 삼각형 수를 줄입니다.
     */
    Asset::FMeshSimplifyResult SimplifyMesh(std::span<const Core::TStaticArray<float, 3>> Positions, std::span<const Uint32> Indices, std::span<const Asset::FVertexInfluence> Influences, std::size_t TargetIndexCount, float MaxError) {
        Asset::FMeshSimplifyResult Result{};
        Result.mIndices.assign(Indices.begin(), Indices.end());

        const std::size_t VertexCount{Positions.size()};
        const bool UseInfluences{Influences.size() == VertexCount};

        if (Result.mIndices.size() % 3 != 0 || Result.mIndices.size() <= TargetIndexCount) {
            return Result;
        }

        for (const Uint32 Index : Result.mIndices) {
            if (Index >= VertexCount) {
                return Result;
            }
        }

        // 서브메시는 공유 정점 버퍼의 일부만 쓰므로, 쓰는 정점만 0부터 다시 번호를 매겨 정점별 배열을 그만큼만 둡니다.
        constexpr Uint32 Unused{std::numeric_limits<Uint32>::max()};
        Core::TArray<Uint32> LocalOf(VertexCount, Unused);
        Core::TArray<Uint32> GlobalOf{};
        Core::TArray<Uint32>& Local{Result.mIndices};

        for (Uint32& Index : Local) {
            if (LocalOf[Index] == Unused) {
                LocalOf[Index] = static_cast<Uint32>(GlobalOf.size());
                GlobalOf.push_back(Index);
            }

            Index = LocalOf[Index];
        }

        const std::size_t LocalCount{GlobalOf.size()};
        Core::TArray<Core::TStaticArray<float, 3>> LocalPositions(LocalCount);
        Core::TArray<Asset::FVertexInfluence> LocalInfluences(UseInfluences ? LocalCount : 0);

        for (std::size_t Vertex{}; Vertex < LocalCount; ++Vertex) {
            LocalPositions[Vertex] = Positions[GlobalOf[Vertex]];

            if (UseInfluences) {
                LocalInfluences[Vertex] = Influences[GlobalOf[Vertex]];
            }
        }

        // 정점 → 삼각형 인접 목록(CSR)입니다. 단계마다 남은 삼각형으로 다시 만듭니다.
        Core::TArray<Uint32> TriangleOffsets(LocalCount + 1);
        Core::TArray<Uint32> VertexTriangles{};
        Core::TArray<Uint32> Cursor(LocalCount);

        const auto BuildAdjacency{[&] {
            std::fill(TriangleOffsets.begin(), TriangleOffsets.end(), 0u);

            for (const Uint32 Index : Local) {
                ++TriangleOffsets[Index + 1];
            }

            for (std::size_t Vertex{}; Vertex < LocalCount; ++Vertex) {
                TriangleOffsets[Vertex + 1] += TriangleOffsets[Vertex];
            }

            VertexTriangles.resize(Local.size());
            std::copy(TriangleOffsets.begin(), TriangleOffsets.end() - 1, Cursor.begin());

            for (std::size_t Corner{}; Corner < Local.size(); ++Corner) {
                VertexTriangles[Cursor[Local[Corner]]++] = static_cast<Uint32>(Corner / 3);
            }
        }};

        BuildAdjacency();

        // 각 변을 쓰는 삼각형이 정확히 두 개가 아니면(열린 가장자리, UV 이음매, 비다양체) 그 정점은 고정합니다.
        // 변 (V, W)를 쓰는 삼각형 수는 V의 인접 삼각형에 W가 나오는 횟수이므로, 정점마다 이웃 W의 횟수를 셉니다.
        Core::TArray<bool> Locked(LocalCount, false);
        {
            Core::TArray<Uint32> Uses(LocalCount, 0u);

            for (Uint32 Vertex{}; Vertex < LocalCount; ++Vertex) {
                for (Uint32 Slot{TriangleOffsets[Vertex]}; Slot < TriangleOffsets[Vertex + 1]; ++Slot) {
                    const std::size_t Base{std::size_t{VertexTriangles[Slot]} * 3};

                    for (Index_t Offset{}; Offset < 3; ++Offset) {
                        ++Uses[Local[Base + Offset]];
                    }
                }

                // 넓이 없는 삼각형이 붙어 자기 자신이 두 번 이상 나오면 고정하고, 센 횟수는 다음 정점을 위해 되돌립니다.
                Locked[Vertex] = Uses[Vertex] != TriangleOffsets[Vertex + 1] - TriangleOffsets[Vertex];

                for (Uint32 Slot{TriangleOffsets[Vertex]}; Slot < TriangleOffsets[Vertex + 1]; ++Slot) {
                    const std::size_t Base{std::size_t{VertexTriangles[Slot]} * 3};

                    for (Index_t Offset{}; Offset < 3; ++Offset) {
                        const Uint32 Neighbor{Local[Base + Offset]};
                        Locked[Vertex] = Locked[Vertex] || (Neighbor != Vertex && Uses[Neighbor] != 2);
                    }
                }

                for (Uint32 Slot{TriangleOffsets[Vertex]}; Slot < TriangleOffsets[Vertex + 1]; ++Slot) {
                    const std::size_t Base{std::size_t{VertexTriangles[Slot]} * 3};

                    for (Index_t Offset{}; Offset < 3; ++Offset) {
                        Uses[Local[Base + Offset]] = 0;
                    }
                }
            }
        }

        // 정점마다 주변 삼각형 평면의 이차식을 면적 가중으로 모읍니다.
        Core::TArray<FQuadric> Quadrics(LocalCount);

        for (std::size_t Corner{}; Corner < Local.size(); Corner += 3) {
            const Uint32 A{Local[Corner]}, B{Local[Corner + 1]}, C{Local[Corner + 2]};
            const FVector3d Normal{Cross(Subtract(LocalPositions[B], LocalPositions[A]), Subtract(LocalPositions[C], LocalPositions[A]))};
            const double Length{std::sqrt(Dot(Normal, Normal))};

            if (Length <= 0.0) {
                continue;
            }

            const double NX{Normal.X / Length}, NY{Normal.Y / Length}, NZ{Normal.Z / Length};
            const double D{-(NX * LocalPositions[A][0] + NY * LocalPositions[A][1] + NZ * LocalPositions[A][2])};
            const double Area{Length * 0.5};

            for (const Uint32 Vertex : {A, B, C}) {
                Quadrics[Vertex].AddPlane(NX, NY, NZ, D, Area);
            }
        }

        const double MaxCost{double{MaxError} * MaxError};
        float ResultCost{};
        Core::TArray<FCandidate> Candidates{};
        Core::TArray<FCandidate> SortScratch{};
        Core::TArray<bool> Touched(LocalCount);
        Core::TArray<Uint32> Remap(LocalCount);

        for (bool First{true}; Local.size() > TargetIndexCount; First = false) {
            const std::size_t TriangleCount{Local.size() / 3};

            if (!First) {
                BuildAdjacency();
            }

            // 변마다 이차식을 한 번만 합쳐 두 방향의 비용을 함께 구합니다.
            // 닫힌 변은 감김 방향이 반대인 삼각형 둘이 쓰므로 From < To인 모서리에서 한 번만 만나고, 열린 변은 양 끝이 고정이라 후보가 되지 않습니다.
            Candidates.clear();

            for (std::size_t Corner{}; Corner < Local.size(); ++Corner) {
                const Uint32 From{Local[Corner]};
                const Uint32 To{Local[Corner - Corner % 3 + (Corner + 1) % 3]};

                if (From > To || (Locked[From] && Locked[To])) {
                    continue;
                }

                FQuadric Merged{Quadrics[From]};
                Merged.Add(Quadrics[To]);

                if (Merged.mWeight <= 0.0) {
                    continue;
                }

                const double ToCost{Locked[From] ? std::numeric_limits<double>::infinity() : std::max(0.0, Merged.Evaluate(LocalPositions[To])) / Merged.mWeight};
                const double FromCost{Locked[To] ? std::numeric_limits<double>::infinity() : std::max(0.0, Merged.Evaluate(LocalPositions[From])) / Merged.mWeight};

                if (ToCost <= MaxCost) {
                    Candidates.push_back({static_cast<float>(ToCost), From, To});
                }

                if (FromCost <= MaxCost) {
                    Candidates.push_back({static_cast<float>(FromCost), To, From});
                }
            }

            if (Candidates.empty()) {
                break;
            }

            SortCandidates(Candidates, SortScratch);

            // 한 번에 여러 정점을 옮기되, 이번 단계에서 이미 바뀐 삼각형을 다시 건드리지 않아 뒤집힘 검사가 유효하게 합니다.
            for (Uint32 Vertex{}; Vertex < LocalCount; ++Vertex) {
                Remap[Vertex] = Vertex;
            }

            std::fill(Touched.begin(), Touched.end(), false);
            std::size_t RemovedTriangles{};
            const std::size_t TrianglesToRemove{TriangleCount - TargetIndexCount / 3};

            for (const FCandidate& Candidate : Candidates) {
                if (RemovedTriangles >= TrianglesToRemove) {
                    break;
                }

                if (Touched[Candidate.mFrom] || Touched[Candidate.mTo]) {
                    continue;
                }

                // 본 영향 비교는 비싸므로 실제로 옮겨 보려는 후보에만 합니다. 두 방향이 대칭이라 후보 생성에서 거르는 것과 결과가 같습니다.
                if (UseInfluences && InfluenceDistance(LocalInfluences[Candidate.mFrom], LocalInfluences[Candidate.mTo]) > MaxInfluenceDistance) {
                    continue;
                }

                // 옮긴 뒤 법선이 뒤집히거나 넓이가 사라지는 삼각형이 생기면 이 후보를 버립니다.
                bool Valid{true};
                std::size_t Collapsed{};

                for (Uint32 Slot{TriangleOffsets[Candidate.mFrom]}; Slot < TriangleOffsets[Candidate.mFrom + 1] && Valid; ++Slot) {
                    const std::size_t Base{std::size_t{VertexTriangles[Slot]} * 3};
                    Core::TStaticArray<Uint32, 3> Triangle{Local[Base], Local[Base + 1], Local[Base + 2]};

                    if (Triangle[0] == Candidate.mTo || Triangle[1] == Candidate.mTo || Triangle[2] == Candidate.mTo) {
                        ++Collapsed;

                        continue;
                    }

                    const FVector3d Before{Cross(Subtract(LocalPositions[Triangle[1]], LocalPositions[Triangle[0]]), Subtract(LocalPositions[Triangle[2]], LocalPositions[Triangle[0]]))};

                    for (Uint32& Vertex : Triangle) {
                        Vertex = Vertex == Candidate.mFrom ? Candidate.mTo : Vertex;
                    }

                    const FVector3d After{Cross(Subtract(LocalPositions[Triangle[1]], LocalPositions[Triangle[0]]), Subtract(LocalPositions[Triangle[2]], LocalPositions[Triangle[0]]))};
                    const double Alignment{Dot(Before, After)};

                    Valid = Alignment > 0.25 * std::sqrt(Dot(Before, Before) * Dot(After, After));
                }

                if (!Valid || Collapsed == 0) {
                    continue;
                }

                Remap[Candidate.mFrom] = Candidate.mTo;
                Quadrics[Candidate.mTo].Add(Quadrics[Candidate.mFrom]);
                ResultCost = std::max(ResultCost, Candidate.mCost);
                RemovedTriangles += Collapsed;

                // 이번 단계에서 바뀌는 삼각형의 정점을 모두 표시해 겹치는 후보를 막습니다.
                for (Uint32 Slot{TriangleOffsets[Candidate.mFrom]}; Slot < TriangleOffsets[Candidate.mFrom + 1]; ++Slot) {
                    const std::size_t Base{std::size_t{VertexTriangles[Slot]} * 3};

                    for (Index_t Offset{}; Offset < 3; ++Offset) {
                        Touched[Local[Base + Offset]] = true;
                    }
                }
            }

            if (RemovedTriangles == 0) {
                break;
            }

            // 옮긴 정점을 반영하고 넓이가 없어진 삼각형을 지웁니다.
            std::size_t Write{};

            for (std::size_t Corner{}; Corner < Local.size(); Corner += 3) {
                const Uint32 A{Remap[Local[Corner]]}, B{Remap[Local[Corner + 1]]}, C{Remap[Local[Corner + 2]]};

                if (A == B || B == C || C == A) {
                    continue;
                }

                Local[Write++] = A;
                Local[Write++] = B;
                Local[Write++] = C;
            }

            Local.resize(Write);
        }

        for (Uint32& Index : Local) {
            Index = GlobalOf[Index];
        }

        Result.mError = std::sqrt(ResultCost);

        return Result;
    }

}

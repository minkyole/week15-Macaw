/**
 * @file FMeshSimplifier.cpp
 * @brief 정점 버퍼를 그대로 두고 인덱스만 줄여 메시 LOD를 만드는 이차 오차(QEM) 단순화입니다.
 * @ingroup Asset
 */

#include "Asset/FMeshSimplifier.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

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
            double mCost{}; ///< 합친 이차식을 면적 합으로 나눈 평균 거리 제곱입니다.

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

        Uint64 EdgeKey(Uint32 A, Uint32 B) {
            return A < B ? (Uint64{A} << 32) | B : (Uint64{B} << 32) | A;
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

        // 각 변을 쓰는 삼각형이 정확히 두 개가 아니면(열린 가장자리, UV 이음매, 비다양체) 그 정점은 고정합니다.
        Core::TArray<bool> Locked(VertexCount, false);
        {
            std::unordered_map<Uint64, Uint32> EdgeUses{};
            EdgeUses.reserve(Result.mIndices.size());

            for (std::size_t Corner{}; Corner < Result.mIndices.size(); Corner += 3) {
                for (Index_t Edge{}; Edge < 3; ++Edge) {
                    ++EdgeUses[EdgeKey(Result.mIndices[Corner + Edge], Result.mIndices[Corner + (Edge + 1) % 3])];
                }
            }

            for (const auto& [Key, Uses] : EdgeUses) {
                if (Uses != 2) {
                    Locked[static_cast<Uint32>(Key >> 32)] = true;
                    Locked[static_cast<Uint32>(Key)] = true;
                }
            }
        }

        // 정점마다 주변 삼각형 평면의 이차식을 면적 가중으로 모읍니다.
        Core::TArray<FQuadric> Quadrics(VertexCount);

        for (std::size_t Corner{}; Corner < Result.mIndices.size(); Corner += 3) {
            const Uint32 A{Result.mIndices[Corner]}, B{Result.mIndices[Corner + 1]}, C{Result.mIndices[Corner + 2]};
            const FVector3d Normal{Cross(Subtract(Positions[B], Positions[A]), Subtract(Positions[C], Positions[A]))};
            const double Length{std::sqrt(Dot(Normal, Normal))};

            if (Length <= 0.0) {
                continue;
            }

            const double NX{Normal.X / Length}, NY{Normal.Y / Length}, NZ{Normal.Z / Length};
            const double D{-(NX * Positions[A][0] + NY * Positions[A][1] + NZ * Positions[A][2])};
            const double Area{Length * 0.5};

            for (const Uint32 Vertex : {A, B, C}) {
                Quadrics[Vertex].AddPlane(NX, NY, NZ, D, Area);
            }
        }

        const double MaxCost{double{MaxError} * MaxError};
        double ResultCost{};
        Core::TArray<Uint32> TriangleOffsets(VertexCount + 1);
        Core::TArray<Uint32> VertexTriangles{};
        Core::TArray<FCandidate> Candidates{};
        Core::TArray<bool> Touched(VertexCount);

        while (Result.mIndices.size() > TargetIndexCount) {
            const std::size_t TriangleCount{Result.mIndices.size() / 3};

            // 정점 → 삼각형 인접 목록을 CSR로 만듭니다.
            std::fill(TriangleOffsets.begin(), TriangleOffsets.end(), 0u);

            for (const Uint32 Index : Result.mIndices) {
                ++TriangleOffsets[Index + 1];
            }

            for (std::size_t Vertex{}; Vertex < VertexCount; ++Vertex) {
                TriangleOffsets[Vertex + 1] += TriangleOffsets[Vertex];
            }

            VertexTriangles.resize(Result.mIndices.size());
            Core::TArray<Uint32> Cursor(TriangleOffsets.begin(), TriangleOffsets.end() - 1);

            for (std::size_t Corner{}; Corner < Result.mIndices.size(); ++Corner) {
                VertexTriangles[Cursor[Result.mIndices[Corner]]++] = static_cast<Uint32>(Corner / 3);
            }

            // 고정되지 않은 정점을 이웃 정점 위치로 옮기는 후보와 그 비용을 모읍니다.
            Candidates.clear();

            for (std::size_t Corner{}; Corner < Result.mIndices.size(); ++Corner) {
                const Uint32 From{Result.mIndices[Corner]};
                const Uint32 To{Result.mIndices[Corner - Corner % 3 + (Corner + 1) % 3]};

                for (const auto [Source, Target] : {std::pair{From, To}, std::pair{To, From}}) {
                    if (Locked[Source] || (UseInfluences && InfluenceDistance(Influences[Source], Influences[Target]) > MaxInfluenceDistance)) {
                        continue;
                    }

                    FQuadric Merged{Quadrics[Source]};
                    Merged.Add(Quadrics[Target]);
                    const double Cost{Merged.mWeight > 0.0 ? std::max(0.0, Merged.Evaluate(Positions[Target])) / Merged.mWeight : 0.0};

                    if (Cost <= MaxCost) {
                        Candidates.push_back({Cost, Source, Target});
                    }
                }
            }

            if (Candidates.empty()) {
                break;
            }

            std::sort(Candidates.begin(), Candidates.end(), [](const FCandidate& First, const FCandidate& Second) {
                return First.mCost < Second.mCost;
            });

            // 한 번에 여러 정점을 옮기되, 이번 단계에서 이미 바뀐 삼각형을 다시 건드리지 않아 뒤집힘 검사가 유효하게 합니다.
            Core::TArray<Uint32> Remap(VertexCount);

            for (Uint32 Vertex{}; Vertex < VertexCount; ++Vertex) {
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

                // 옮긴 뒤 법선이 뒤집히거나 넓이가 사라지는 삼각형이 생기면 이 후보를 버립니다.
                bool Valid{true};
                std::size_t Collapsed{};

                for (Uint32 Slot{TriangleOffsets[Candidate.mFrom]}; Slot < TriangleOffsets[Candidate.mFrom + 1] && Valid; ++Slot) {
                    const std::size_t Base{std::size_t{VertexTriangles[Slot]} * 3};
                    Core::TStaticArray<Uint32, 3> Triangle{Result.mIndices[Base], Result.mIndices[Base + 1], Result.mIndices[Base + 2]};

                    if (Triangle[0] == Candidate.mTo || Triangle[1] == Candidate.mTo || Triangle[2] == Candidate.mTo) {
                        ++Collapsed;

                        continue;
                    }

                    const FVector3d Before{Cross(Subtract(Positions[Triangle[1]], Positions[Triangle[0]]), Subtract(Positions[Triangle[2]], Positions[Triangle[0]]))};

                    for (Uint32& Vertex : Triangle) {
                        Vertex = Vertex == Candidate.mFrom ? Candidate.mTo : Vertex;
                    }

                    const FVector3d After{Cross(Subtract(Positions[Triangle[1]], Positions[Triangle[0]]), Subtract(Positions[Triangle[2]], Positions[Triangle[0]]))};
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
                        Touched[Result.mIndices[Base + Offset]] = true;
                    }
                }
            }

            if (RemovedTriangles == 0) {
                break;
            }

            // 옮긴 정점을 반영하고 넓이가 없어진 삼각형을 지웁니다.
            std::size_t Write{};

            for (std::size_t Corner{}; Corner < Result.mIndices.size(); Corner += 3) {
                const Uint32 A{Remap[Result.mIndices[Corner]]}, B{Remap[Result.mIndices[Corner + 1]]}, C{Remap[Result.mIndices[Corner + 2]]};

                if (A == B || B == C || C == A) {
                    continue;
                }

                Result.mIndices[Write++] = A;
                Result.mIndices[Write++] = B;
                Result.mIndices[Write++] = C;
            }

            Result.mIndices.resize(Write);
        }

        Result.mError = static_cast<float>(std::sqrt(ResultCost));

        return Result;
    }

}

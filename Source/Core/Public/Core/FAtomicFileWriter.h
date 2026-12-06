/**
 * @file FAtomicFileWriter.h
 * @brief 임시 파일 기록과 원본 파일 교체의 수명을 관리합니다.
 * @ingroup Core
 */

#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/Types.h"

#include <filesystem>
#include <fstream>

namespace Core {

    /**
     * @brief 완성된 임시 파일만 원본과 교체하고 미완료 파일을 범위 종료 시 정리합니다.
     */
    class FAtomicFileWriter {
    public:
        /**
         * @brief 파일이 열리지 않은 저장 객체를 생성합니다.
         */
        FAtomicFileWriter() = default;

        /**
         * @brief 커밋하지 않은 임시 파일과 스트림을 정리합니다.
         */
        ~FAtomicFileWriter();

        /**
         * @brief 임시 파일 소유권의 중복을 금지합니다.
         */
        FAtomicFileWriter(const Core::FAtomicFileWriter&) = delete;

        /**
         * @brief 임시 파일 소유권의 복사 대입을 금지합니다.
         */
        Core::FAtomicFileWriter& operator=(const Core::FAtomicFileWriter&) = delete;

    public:
        /**
         * @brief 대상과 같은 폴더에 고유한 임시 파일을 엽니다.
         * @param[in] Path 교체할 대상 경로입니다.
         * @param[out] Error 실패 원인입니다.
         * @return 임시 파일을 열면 true입니다.
         */
        bool Open(const std::filesystem::path& Path, Core::FString& Error);

        /**
         * @brief 바이너리 모드로 열린 출력 스트림을 반환합니다.
         * @return 이 객체가 소유하는 출력 스트림입니다.
         * @pre Open이 성공해야 합니다.
         */
        std::ostream& GetStream();

        bool OpenReadback(std::ifstream& Input, Core::FString& Error);

        /**
         * @brief 기록과 닫기를 검증한 후 임시 파일로 대상을 교체합니다.
         * @param[out] Error 실패 원인입니다.
         * @return 파일 교체에 성공하면 true입니다.
         */
        bool Commit(Core::FString& Error);

    private:
        /**
         * @brief 열린 스트림을 닫고 남아 있는 임시 파일을 제거합니다.
         */
        void Discard();

    private:
        /**
         * @brief 최종 교체할 파일의 절대 경로입니다.
         */
        std::filesystem::path mTarget{};

        /**
         * @brief 커밋 전까지 소유하는 임시 파일 경로입니다.
         */
        std::filesystem::path mTemporary{};

        /**
         * @brief 임시 파일에 기록할 출력 스트림입니다.
         */
        std::ofstream mStream{};
    };

}

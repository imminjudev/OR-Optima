package com.oroptima.backend.dto;

import com.fasterxml.jackson.databind.JsonNode;

import jakarta.validation.constraints.NotNull;
import jakarta.validation.constraints.Positive;
import jakarta.validation.constraints.Size;

import org.springframework.data.domain.Page;

import java.math.BigDecimal;
import java.time.Instant;
import java.util.List;

public final class HistoryDtos {

    private HistoryDtos() {
    }

    // 공통 페이지 조회 응답
    public record PageResponse<T>(

            List<T> items,

            int page,

            int size,

            long totalElements,

            int totalPages

    ) {

        public static <T> PageResponse<T> from(
                Page<T> result
        ) {

            return new PageResponse<>(

                    result.getContent(),

                    result.getNumber(),

                    result.getSize(),

                    result.getTotalElements(),

                    result.getTotalPages()
            );
        }
    }

    // 데이터셋 상세 조회
    public record DatasetDetail(

            Long id,

            String problemId,

            Instant createdAt,

            JsonNode problemDocument

    ) {
    }

    // 실험 상세 조회
    public record ExperimentDetail(

            ExperimentSummary experiment,

            JsonNode parameters,

            JsonNode result,

            String errorMessage

    ) {
    }

    // 비교할 실험 ID 목록
    public record CompareRequest(

            @NotNull
            @Size(min = 2, max = 20)
            List<@NotNull @Positive Long> jobIds

    ) {
    }

    // 알고리즘 비교 결과 한 행
    public record ComparisonRow(

            Long jobId,

            Long datasetId,

            String algorithm,

            long seed,

            JsonNode parameters,

            String solverStatus,

            boolean hasSolution,

            boolean verified,

            boolean provenOptimal,

            BigDecimal objectiveValue,

            Double runtimeMillis,

            BigDecimal gapToBestPercent,

            BigDecimal optimalityGapPercent,

            JsonNode metrics

    ) {
    }

    // 전체 비교 결과
    public record ComparisonResponse(

            String problemId,

            BigDecimal bestObservedObjective,

            BigDecimal provenOptimalObjective,

            List<ComparisonRow> rows

    ) {
    }
}
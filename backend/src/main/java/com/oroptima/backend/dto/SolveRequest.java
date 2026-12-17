package com.oroptima.backend.dto;

import com.fasterxml.jackson.databind.JsonNode;

import jakarta.validation.constraints.*;

public record SolveRequest(

        @NotBlank
        @Pattern(
                regexp = "fifo|spt|priority|greedy|sa|ga|ga-ls|robust-sa|cp-sat",
                message = "Unsupported algorithm"
        )
        String algorithm,

        @Min(1)
        @Max(100000)
        Integer budget,

        @Min(0)
        Integer seed,

        @Min(1)
        @Max(300)
        Integer timeLimitSeconds,

        @Min(1)
        @Max(8)
        Integer workers,

        @NotNull
        JsonNode problemDocument,

        RobustOptions robustOptions

) {

    public SolveRequest {

        if (budget == null) {
            budget = 200;
        }

        if (seed == null) {
            seed = 42;
        }

        if (timeLimitSeconds == null) {
            timeLimitSeconds = 30;
        }

        if (workers == null) {
            workers = 1;
        }

        if ("robust-sa".equals(algorithm)
                && robustOptions == null) {

            robustOptions = RobustOptions.defaults();
        }
    }

    // 기존 코드 및 테스트 호환용 생성자
    public SolveRequest(
            String algorithm,
            Integer budget,
            Integer seed,
            Integer timeLimitSeconds,
            Integer workers,
            JsonNode problemDocument
    ) {

        this(
                algorithm,
                budget,
                seed,
                timeLimitSeconds,
                workers,
                problemDocument,
                null
        );
    }
}
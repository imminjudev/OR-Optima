package com.oroptima.backend.dto;

import com.oroptima.backend.entity.ExperimentStatus;

import java.math.BigDecimal;
import java.time.Instant;

public record ExperimentSummary(

        Long id,

        Long datasetId,

        String problemId,

        String algorithm,

        ExperimentStatus status,

        long seed,

        BigDecimal objectiveValue,

        Double runtimeMillis,

        Instant createdAt,

        Instant startedAt,

        Instant completedAt

) {
}
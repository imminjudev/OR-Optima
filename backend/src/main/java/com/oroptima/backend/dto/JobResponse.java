package com.oroptima.backend.dto;

import com.fasterxml.jackson.databind.JsonNode;

import com.oroptima.backend.entity.ExperimentStatus;

import java.math.BigDecimal;
import java.time.Instant;

public record JobResponse(

        Long jobId,

        Long datasetId,

        String problemId,

        String algorithm,

        ExperimentStatus status,

        long seed,

        BigDecimal objectiveValue,

        Double runtimeMillis,

        Instant createdAt,

        Instant startedAt,

        Instant completedAt,

        String errorMessage,

        JsonNode result

) {
}
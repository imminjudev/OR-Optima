package com.oroptima.backend.dto;

import java.time.Instant;

public record DatasetSummary(

        Long id,

        String problemId,

        Instant createdAt

) {
}
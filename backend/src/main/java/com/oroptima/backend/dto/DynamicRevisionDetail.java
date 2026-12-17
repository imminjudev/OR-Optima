package com.oroptima.backend.dto;

import com.fasterxml.jackson.databind.JsonNode;

import java.time.Instant;

public record DynamicRevisionDetail(

        Long revisionId,

        Long experimentId,

        Long parentRevisionId,

        Instant createdAt,

        JsonNode result

) {
}
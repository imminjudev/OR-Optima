package com.oroptima.backend.dto;

import com.fasterxml.jackson.databind.JsonNode;

import java.time.Instant;

public record SimulationDetail(

        Long simulationId,

        Long experimentId,

        Instant createdAt,

        JsonNode result

) {
}
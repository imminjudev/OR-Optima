package com.oroptima.backend.dto;

public record HealthResponse(

        String application,

        String status,

        String version,

        boolean engineIntegrated,

        boolean databaseIntegrated

) {
}
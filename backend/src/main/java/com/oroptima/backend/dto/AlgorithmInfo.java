package com.oroptima.backend.dto;

public record AlgorithmInfo(

        String code,

        String name,

        String category,

        String language,

        boolean backendExecutable

) {
}
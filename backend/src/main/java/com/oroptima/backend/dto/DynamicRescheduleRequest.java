package com.oroptima.backend.dto;

import com.fasterxml.jackson.databind.JsonNode;

public record DynamicRescheduleRequest(

        Integer budget,

        Long seed,

        Double stabilityWeight,

        JsonNode event

) {

    public DynamicRescheduleRequest {

        if (budget == null) {
            budget = 100;
        }

        if (seed == null) {
            seed = 42L;
        }

        if (stabilityWeight == null) {
            stabilityWeight = 1.0;
        }
    }

    public void validate() {

        if (budget < 1 || budget > 5000) {

            throw new IllegalArgumentException(
                    "budget must be between 1 and 5000"
            );
        }

        if (seed < 0 || seed > 4294967295L) {

            throw new IllegalArgumentException(
                    "Invalid random seed"
            );
        }

        if (!Double.isFinite(stabilityWeight)
                || stabilityWeight < 0
                || stabilityWeight > 10000) {

            throw new IllegalArgumentException(
                    "stabilityWeight must be between 0 and 10000"
            );
        }

        if (event == null || !event.isObject()) {

            throw new IllegalArgumentException(
                    "Event must be an object"
            );
        }

        readInt(event, "schemaVersion", 1, 1);

        String type = event.path("type").asText();

        if (!"surgeryDelay".equals(type)
                && !"emergencyArrival".equals(type)) {

            throw new IllegalArgumentException(
                    "Unsupported event type"
            );
        }

        readInt(
                event,
                "occurredAt",
                0,
                10080
        );

        if ("surgeryDelay".equals(type)) {

            readText(event, "surgeryId");

            readInt(
                    event,
                    "additionalMinutes",
                    1,
                    10080
            );

        } else {

            JsonNode surgery = event.path("surgery");

            if (!surgery.isObject()) {

                throw new IllegalArgumentException(
                        "Missing emergency surgery"
                );
            }

            readText(surgery, "id");
        }
    }

    public static int readInt(
            JsonNode object,
            String field,
            int minimum,
            int maximum
    ) {

        JsonNode value = object.path(field);

        if (!value.isIntegralNumber()
                || !value.canConvertToInt()) {

            throw new IllegalArgumentException(
                    field + " must be an integer"
            );
        }

        int number = value.asInt();

        if (number < minimum || number > maximum) {

            throw new IllegalArgumentException(
                    field + " is out of range"
            );
        }

        return number;
    }

    public static String readText(
            JsonNode object,
            String field
    ) {

        JsonNode value = object.path(field);

        if (!value.isTextual()
                || value.asText().isBlank()
                || value.asText().length() > 255) {

            throw new IllegalArgumentException(
                    "Invalid text field: " + field
            );
        }

        return value.asText();
    }
}
package com.oroptima.backend.validation;

import com.fasterxml.jackson.databind.JsonNode;

import org.springframework.stereotype.Component;

import java.util.HashSet;
import java.util.Set;

@Component
public class ProblemValidator {

    private static final Set<String> SPECIALTIES =
            Set.of(
                    "GeneralSurgery",
                    "Orthopedics",
                    "CardiacSurgery"
            );

    private static final Set<String> PRIORITIES =
            Set.of(
                    "Elective",
                    "Emergency"
            );

    private static final Set<String> EQUIPMENT_TYPES =
            Set.of(
                    "CArm",
                    "Ultrasound",
                    "Laparoscope",
                    "HeartLungMachine"
            );

    private static final int MAX_HORIZON = 10080;

    public void validate(
            JsonNode document,
            String algorithm
    ) {

        require(
                document != null && document.isObject(),
                "Problem document must be an object"
        );

        require(
                document.path("schemaVersion")
                        .isIntegralNumber()
                        && document.path("schemaVersion").asInt() == 1,
                "Unsupported schema version"
        );

        JsonNode problem = document.path("problem");

        require(
                problem.isObject(),
                "Missing problem object"
        );

        validateText(
                problem.path("id"),
                "problem.id"
        );

        int horizon = readInt(
                problem,
                "horizonMinutes",
                1,
                MAX_HORIZON
        );

        boolean exact = "cp-sat".equals(algorithm);

        JsonNode surgeries = readArray(
                problem,
                "surgeries",
                1,
                exact ? 20 : 500
        );

        JsonNode rooms = readArray(
                problem,
                "rooms",
                0,
                100
        );

        JsonNode surgeons = readArray(
                problem,
                "surgeons",
                0,
                200
        );

        JsonNode nurses = readArray(
                problem,
                "nurses",
                0,
                300
        );

        JsonNode equipment = readArray(
                problem,
                "equipment",
                0,
                300
        );

        if (exact) {

            require(
                    rooms.size()
                            + surgeons.size()
                            + nurses.size()
                            + equipment.size() <= 100,

                    "CP-SAT supports at most 100 resources "
                            + "through this API"
            );
        }

        validateIds(surgeries, "surgeries");
        validateIds(rooms, "rooms");
        validateIds(surgeons, "surgeons");
        validateIds(nurses, "nurses");
        validateIds(equipment, "equipment");

        // 1. 수술 정보 검사
        for (JsonNode surgery : surgeries) {

            validateText(
                    surgery.path("name"),
                    "surgery.name"
            );

            validateEnum(
                    surgery.path("specialty"),
                    SPECIALTIES,
                    "surgery.specialty"
            );

            validateEnum(
                    surgery.path("priority"),
                    PRIORITIES,
                    "surgery.priority"
            );

            readInt(
                    surgery,
                    "estimatedDuration",
                    1,
                    MAX_HORIZON
            );

            readInt(
                    surgery,
                    "releaseTime",
                    0,
                    horizon
            );

            readInt(
                    surgery,
                    "requiredNurses",
                    0,
                    300
            );

            validateEquipmentArray(
                    surgery,
                    "requiredFixedEquipment"
            );

            validateEquipmentArray(
                    surgery,
                    "requiredMobileEquipment"
            );
        }

        // 2. 수술실 정보 검사
        for (JsonNode room : rooms) {

            validateAvailability(
                    room,
                    horizon,
                    true
            );

            readInt(
                    room,
                    "turnoverMinutes",
                    0,
                    MAX_HORIZON
            );

            validateEquipmentArray(
                    room,
                    "fixedEquipment"
            );
        }

        // 3. 의사 정보 검사
        for (JsonNode surgeon : surgeons) {

            validateAvailability(
                    surgeon,
                    horizon,
                    true
            );

            validateEnum(
                    surgeon.path("specialty"),
                    SPECIALTIES,
                    "surgeon.specialty"
            );

            validateWorkLimits(surgeon);
        }

        // 4. 간호사 정보 검사
        for (JsonNode nurse : nurses) {

            validateAvailability(
                    nurse,
                    horizon,
                    true
            );

            validateWorkLimits(nurse);
        }

        // 5. 이동형 장비 검사
        for (JsonNode item : equipment) {

            validateAvailability(
                    item,
                    horizon,
                    false
            );

            validateEnum(
                    item.path("type"),
                    EQUIPMENT_TYPES,
                    "equipment.type"
            );
        }

        // 6. 목적함수 가중치 검사
        JsonNode weights = problem.path("weights");

        require(
                weights.isObject(),
                "Missing weights object"
        );

        for (String key : Set.of(
                "idle",
                "overtime",
                "electiveWaiting",
                "emergencyWaiting"
        )) {

            JsonNode node = weights.path(key);

            require(
                    node.isNumber(),
                    "Invalid weight: " + key
            );

            double value = node.asDouble();

            require(
                    Double.isFinite(value)
                            && value >= 0
                            && value <= 10000,

                    "Weight out of range: " + key
            );

            if (exact) {

                require(
                        value == Math.rint(value),

                        "CP-SAT requires integer weights"
                );
            }
        }
    }

    private void validateIds(
            JsonNode array,
            String field
    ) {

        Set<String> ids = new HashSet<>();

        for (JsonNode item : array) {

            require(
                    item.isObject(),
                    "Invalid item in " + field
            );

            JsonNode id = item.path("id");

            validateText(id, field + ".id");

            require(
                    ids.add(id.asText()),

                    "Duplicate ID in " + field
                            + ": " + id.asText()
            );
        }
    }

    private void validateAvailability(
            JsonNode resource,
            int horizon,
            boolean hasRegularEnd
    ) {

        JsonNode availability =
                resource.path("availability");

        require(
                availability.isObject(),
                "Missing availability"
        );

        int start = readInt(
                availability,
                "start",
                0,
                horizon
        );

        int end = readInt(
                availability,
                "end",
                0,
                horizon
        );

        require(
                start < end,
                "Invalid availability interval"
        );

        if (hasRegularEnd) {

            readInt(
                    resource,
                    "regularEnd",
                    start,
                    end
            );
        }
    }

    private void validateWorkLimits(
            JsonNode staff
    ) {

        JsonNode limits = staff.path("limits");

        require(
                limits.isObject(),
                "Missing work limits"
        );

        readInt(
                limits,
                "maxContinuousMinutes",
                1,
                MAX_HORIZON
        );

        readInt(
                limits,
                "minBreakMinutes",
                1,
                MAX_HORIZON
        );
    }

    private void validateEquipmentArray(
            JsonNode object,
            String field
    ) {

        JsonNode array = readArray(
                object,
                field,
                0,
                64
        );

        for (JsonNode value : array) {

            validateEnum(
                    value,
                    EQUIPMENT_TYPES,
                    field
            );
        }
    }

    private void validateEnum(
            JsonNode node,
            Set<String> allowed,
            String field
    ) {

        require(
                node.isTextual()
                        && allowed.contains(node.asText()),

                "Invalid value for " + field
        );
    }

    private void validateText(
            JsonNode node,
            String field
    ) {

        require(
                node.isTextual()
                        && !node.asText().isBlank()
                        && node.asText().length() <= 255,

                "Invalid text field: " + field
        );
    }

    private JsonNode readArray(
            JsonNode object,
            String field,
            int min,
            int max
    ) {

        JsonNode array = object.path(field);

        require(
                array.isArray(),
                "Missing or invalid array: " + field
        );

        require(
                array.size() >= min
                        && array.size() <= max,

                field + " must contain between "
                        + min + " and " + max + " items"
        );

        return array;
    }

    private int readInt(
            JsonNode object,
            String field,
            int min,
            int max
    ) {

        JsonNode node = object.path(field);

        require(
                node.isIntegralNumber()
                        && node.canConvertToInt(),

                "Expected integer: " + field
        );

        int value = node.asInt();

        require(
                value >= min && value <= max,

                field + " must be between "
                        + min + " and " + max
        );

        return value;
    }

    private void require(
            boolean condition,
            String message
    ) {

        if (!condition) {

            throw new IllegalArgumentException(
                    message
            );
        }
    }
}
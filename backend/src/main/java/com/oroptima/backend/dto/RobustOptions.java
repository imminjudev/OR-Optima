package com.oroptima.backend.dto;

import java.util.List;

public record RobustOptions(

        Integer scenarioCount,
        Long scenarioSeed,
        Double robustnessWeight,
        Double tailWeight,
        Double tailFraction,
        Double generalSurgeryCv,
        Double orthopedicsCv,
        Double cardiacSurgeryCv

) {

    public static final int MAX_SCENARIOS = 4096;

    public static final long MAX_SCENARIO_SEED = 4294967295L;

    public static final long MAX_SCENARIO_EVALUATIONS = 1_000_000L;

    public RobustOptions {

        if (scenarioCount == null) {
            scenarioCount = 32;
        }

        if (scenarioSeed == null) {
            scenarioSeed = 4242L;
        }

        if (robustnessWeight == null) {
            robustnessWeight = 0.5;
        }

        if (tailWeight == null) {
            tailWeight = 0.25;
        }

        if (tailFraction == null) {
            tailFraction = 0.1;
        }

        if (generalSurgeryCv == null) {
            generalSurgeryCv = 0.2;
        }

        if (orthopedicsCv == null) {
            orthopedicsCv = 0.2;
        }

        if (cardiacSurgeryCv == null) {
            cardiacSurgeryCv = 0.2;
        }
    }

    public static RobustOptions defaults() {

        return new RobustOptions(
                null,
                null,
                null,
                null,
                null,
                null,
                null,
                null
        );
    }

    public static RobustOptions resolve(
            String algorithm,
            int budget,
            RobustOptions options
    ) {

        if (!"robust-sa".equals(algorithm)) {

            if (options != null) {

                throw new IllegalArgumentException(
                        "robustOptions is only supported by robust-sa"
                );
            }

            return null;
        }

        RobustOptions resolved =
                options == null ? defaults() : options;

        resolved.validate(budget);

        return resolved;
    }

    public void validate(int budget) {

        if (scenarioCount < 1
                || scenarioCount > MAX_SCENARIOS) {

            throw new IllegalArgumentException(
                    "scenarioCount must be between 1 and "
                            + MAX_SCENARIOS
            );
        }

        if (scenarioSeed < 0
                || scenarioSeed > MAX_SCENARIO_SEED) {

            throw new IllegalArgumentException(
                    "scenarioSeed must be between 0 and "
                            + MAX_SCENARIO_SEED
            );
        }

        validateProbability(
                "robustnessWeight",
                robustnessWeight
        );

        validateProbability(
                "tailWeight",
                tailWeight
        );

        if (!Double.isFinite(tailFraction)
                || tailFraction <= 0.0
                || tailFraction > 1.0) {

            throw new IllegalArgumentException(
                    "tailFraction must be greater than 0 and at most 1"
            );
        }

        validateCv("generalSurgeryCv", generalSurgeryCv);

        validateCv("orthopedicsCv", orthopedicsCv);

        validateCv("cardiacSurgeryCv", cardiacSurgeryCv);

        long evaluations = (long) budget * scenarioCount;

        if (evaluations > MAX_SCENARIO_EVALUATIONS) {

            throw new IllegalArgumentException(
                    "budget * scenarioCount must not exceed "
                            + MAX_SCENARIO_EVALUATIONS
            );
        }
    }

    private static void validateProbability(
            String name,
            double value
    ) {

        if (!Double.isFinite(value)
                || value < 0.0
                || value > 1.0) {

            throw new IllegalArgumentException(
                    name + " must be between 0 and 1"
            );
        }
    }

    private static void validateCv(
            String name,
            double value
    ) {

        if (!Double.isFinite(value) || value < 0.0) {

            throw new IllegalArgumentException(
                    name + " must be finite and nonnegative"
            );
        }
    }

    public List<String> cliArguments() {

        return List.of(

                String.valueOf(scenarioCount),

                String.valueOf(scenarioSeed),

                String.valueOf(robustnessWeight),

                String.valueOf(tailWeight),

                String.valueOf(tailFraction),

                String.valueOf(generalSurgeryCv),

                String.valueOf(orthopedicsCv),

                String.valueOf(cardiacSurgeryCv)
        );
    }
}
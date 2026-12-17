package com.oroptima.backend.dto;

import java.util.List;

public record SimulationRequest(

        Integer trials,

        Long seed,

        Double generalSurgeryCv,

        Double orthopedicsCv,

        Double cardiacSurgeryCv

) {

    public static final int MAX_TRIALS = 4096;

    public static final long MAX_SEED = 4294967295L;

    public SimulationRequest {

        if (trials == null) {
            trials = 256;
        }

        if (seed == null) {
            seed = 987654321L;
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

    public void validate() {

        if (trials < 1 || trials > MAX_TRIALS) {

            throw new IllegalArgumentException(
                    "trials must be between 1 and " + MAX_TRIALS
            );
        }

        if (seed < 0 || seed > MAX_SEED) {

            throw new IllegalArgumentException(
                    "seed must be between 0 and " + MAX_SEED
            );
        }

        validateCv("generalSurgeryCv", generalSurgeryCv);

        validateCv("orthopedicsCv", orthopedicsCv);

        validateCv("cardiacSurgeryCv", cardiacSurgeryCv);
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

                String.valueOf(trials),

                String.valueOf(seed),

                String.valueOf(generalSurgeryCv),

                String.valueOf(orthopedicsCv),

                String.valueOf(cardiacSurgeryCv)
        );
    }
}
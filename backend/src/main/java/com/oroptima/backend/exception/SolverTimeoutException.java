package com.oroptima.backend.exception;

public class SolverTimeoutException
        extends IllegalStateException {

    public SolverTimeoutException(
            String message
    ) {

        super(message);
    }
}
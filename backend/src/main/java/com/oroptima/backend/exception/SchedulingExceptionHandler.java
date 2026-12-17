package com.oroptima.backend.exception;

import com.oroptima.backend.controller.SchedulingController;
import com.oroptima.backend.controller.HistoryController;
import com.oroptima.backend.controller.SimulationController;
import com.oroptima.backend.controller.DynamicRescheduleController;

import org.springframework.http.HttpStatus;
import org.springframework.http.HttpStatusCode;
import org.springframework.http.MediaType;
import org.springframework.http.ProblemDetail;
import org.springframework.http.ResponseEntity;

import org.springframework.http.converter.HttpMessageNotReadableException;

import org.springframework.web.bind.MethodArgumentNotValidException;
import org.springframework.web.bind.annotation.ExceptionHandler;
import org.springframework.web.bind.annotation.RestControllerAdvice;

import org.springframework.web.server.ResponseStatusException;

import org.springframework.web.method.annotation.MethodArgumentTypeMismatchException;

@RestControllerAdvice(
        assignableTypes = {

                SchedulingController.class,

                HistoryController.class,

                SimulationController.class,

                DynamicRescheduleController.class
        }
)
public class SchedulingExceptionHandler {

    @ExceptionHandler(
            MethodArgumentNotValidException.class
    )
    public ResponseEntity<ProblemDetail> handleValidation(

            MethodArgumentNotValidException exception
    ) {

        String message = exception
                .getBindingResult()
                .getFieldErrors()
                .stream()

                .map(error ->
                        error.getField()
                        + ": "
                        + error.getDefaultMessage()
                )

                .findFirst()

                .orElse("Invalid request");

        return error(

                HttpStatus.BAD_REQUEST,

                message
        );
    }

    @ExceptionHandler(
            IllegalArgumentException.class
    )
    public ResponseEntity<ProblemDetail> handleInvalidArgument(

            IllegalArgumentException exception
    ) {

        return error(

                HttpStatus.BAD_REQUEST,

                exception.getMessage()
        );
    }

    @ExceptionHandler(
            HttpMessageNotReadableException.class
    )
    public ResponseEntity<ProblemDetail> handleInvalidJson(

            HttpMessageNotReadableException exception
    ) {

        return error(

                HttpStatus.BAD_REQUEST,

                "Malformed JSON request"
        );
    }

    @ExceptionHandler(
            ResponseStatusException.class
    )
    public ResponseEntity<ProblemDetail> handleStatus(

            ResponseStatusException exception
    ) {

        return error(

                exception.getStatusCode(),

                exception.getReason() == null
                        ? "Scheduling request failed"
                        : exception.getReason()
        );
    }

    @ExceptionHandler(
            MethodArgumentTypeMismatchException.class
    )
    public ResponseEntity<ProblemDetail> handleTypeMismatch(

            MethodArgumentTypeMismatchException exception
    ) {

        return error(

                HttpStatus.BAD_REQUEST,

                "Invalid parameter: "
                        + exception.getName()
        );
    }

    private ResponseEntity<ProblemDetail> error(

            HttpStatusCode status,

            String message
    ) {

        ProblemDetail problem =
                ProblemDetail.forStatusAndDetail(

                        status,

                        message
                );

        return ResponseEntity

                .status(status)

                .contentType(
                        MediaType.APPLICATION_PROBLEM_JSON
                )

                .body(problem);
    }
}
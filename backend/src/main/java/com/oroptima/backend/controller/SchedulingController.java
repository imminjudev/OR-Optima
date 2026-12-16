package com.oroptima.backend.controller;

import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.SolveRequest;
import com.oroptima.backend.service.SchedulingService;

import jakarta.validation.Valid;

import org.springframework.http.MediaType;
import org.springframework.web.bind.annotation.*;

@RestController
@RequestMapping("/api/scheduling")
public class SchedulingController {

    private final SchedulingService schedulingService;

    public SchedulingController(
            SchedulingService schedulingService
    ) {

        this.schedulingService = schedulingService;
    }

    @PostMapping(
            value = "/solve",
            consumes = MediaType.APPLICATION_JSON_VALUE,
            produces = MediaType.APPLICATION_JSON_VALUE
    )
    public ObjectNode solve(
            @Valid @RequestBody SolveRequest request
    ) {

        return schedulingService.solve(request);
    }
}
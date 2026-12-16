package com.oroptima.backend.controller;

import com.fasterxml.jackson.databind.node.ObjectNode;

import com.oroptima.backend.dto.JobResponse;
import com.oroptima.backend.dto.SolveRequest;

import com.oroptima.backend.service.SchedulingService;
import com.oroptima.backend.service.SchedulingJobService;

import jakarta.validation.Valid;

import org.springframework.http.MediaType;
import org.springframework.http.ResponseEntity;

import org.springframework.web.bind.annotation.*;

import java.net.URI;

@RestController
@RequestMapping("/api/scheduling")
public class SchedulingController {

    private final SchedulingService schedulingService;

    private final SchedulingJobService jobService;

    public SchedulingController(
            SchedulingService schedulingService,

            SchedulingJobService jobService
    ) {

        this.schedulingService = schedulingService;
        this.jobService = jobService;
    }

    // 기존 동기식 스케줄링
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

    // 비동기 작업 등록
    @PostMapping(
            value = "/jobs",

            consumes = MediaType.APPLICATION_JSON_VALUE,

            produces = MediaType.APPLICATION_JSON_VALUE
    )
    public ResponseEntity<JobResponse> submit(
            @Valid @RequestBody SolveRequest request
    ) {

        JobResponse response =
                jobService.submit(request);

        URI location = URI.create(

                "/api/scheduling/jobs/"
                        + response.jobId()
        );

        return ResponseEntity
                .accepted()
                .location(location)
                .body(response);
    }

    // 비동기 작업 상태 및 결과 조회
    @GetMapping("/jobs/{jobId}")
    public JobResponse get(
            @PathVariable("jobId") Long jobId
    ) {

        return jobService.get(jobId);
    }
}
package com.oroptima.backend.controller;

import com.oroptima.backend.dto.SimulationRequest;
import com.oroptima.backend.dto.SimulationDetail;

import com.oroptima.backend.dto.HistoryDtos.PageResponse;

import com.oroptima.backend.repository.SimulationEvaluationRepository;

import com.oroptima.backend.service.SimulationService;

import org.springframework.http.ResponseEntity;

import org.springframework.web.bind.annotation.*;

import java.net.URI;

@RestController
@RequestMapping("/api")
public class SimulationController {

    private final SimulationService service;

    public SimulationController(
            SimulationService service
    ) {

        this.service = service;
    }

    // 시뮬레이션 실행 및 저장
    @PostMapping("/experiments/{id}/simulations")
    public ResponseEntity<SimulationDetail> evaluate(

            @PathVariable("id")
            Long experimentId,

            @RequestBody
            SimulationRequest request
    ) {

        SimulationDetail result =
                service.evaluate(
                        experimentId,
                        request
                );

        URI location = URI.create(

                "/api/simulations/"
                        + result.simulationId()
        );

        return ResponseEntity

                .created(location)

                .body(result);
    }

    // 시뮬레이션 상세 결과
    @GetMapping("/simulations/{id}")
    public SimulationDetail get(

            @PathVariable("id")
            Long simulationId
    ) {

        return service.get(simulationId);
    }

    // 실험별 시뮬레이션 이력
    @GetMapping("/experiments/{id}/simulations")
    public PageResponse<SimulationEvaluationRepository.Summary> list(

            @PathVariable("id")
            Long experimentId,

            @RequestParam(
                    name = "page",
                    defaultValue = "0"
            )
            int page,

            @RequestParam(
                    name = "size",
                    defaultValue = "20"
            )
            int size
    ) {

        return service.list(
                experimentId,
                page,
                size
        );
    }
}
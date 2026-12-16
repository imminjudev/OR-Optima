package com.oroptima.backend.controller;

import com.oroptima.backend.dto.DatasetSummary;
import com.oroptima.backend.dto.ExperimentSummary;
import com.oroptima.backend.dto.HistoryDtos.*;

import com.oroptima.backend.entity.ExperimentStatus;

import com.oroptima.backend.service.ExperimentHistoryService;

import jakarta.validation.Valid;

import org.springframework.web.bind.annotation.*;

@RestController
@RequestMapping("/api")
public class HistoryController {

    private final ExperimentHistoryService service;

    public HistoryController(
            ExperimentHistoryService service
    ) {

        this.service = service;
    }

    // 데이터셋 목록
    @GetMapping("/datasets")
    public PageResponse<DatasetSummary> datasets(

            @RequestParam(
                    name = "problemId",
                    required = false
            )
            String problemId,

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

        return service.datasets(

                problemId,

                page,

                size
        );
    }

    // 데이터셋 상세
    @GetMapping("/datasets/{id}")
    public DatasetDetail dataset(

            @PathVariable("id")
            Long id
    ) {

        return service.dataset(id);
    }

    // 실험 목록 및 검색
    @GetMapping("/experiments")
    public PageResponse<ExperimentSummary> experiments(

            @RequestParam(
                    name = "algorithm",
                    required = false
            )
            String algorithm,

            @RequestParam(
                    name = "status",
                    required = false
            )
            ExperimentStatus status,

            @RequestParam(
                    name = "problemId",
                    required = false
            )
            String problemId,

            @RequestParam(
                    name = "datasetId",
                    required = false
            )
            Long datasetId,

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

        return service.experiments(

                algorithm,

                status,

                problemId,

                datasetId,

                page,

                size
        );
    }

    // 실험 상세
    @GetMapping("/experiments/{id}")
    public ExperimentDetail experiment(

            @PathVariable("id")
            Long id
    ) {

        return service.experiment(id);
    }

    // 실험 비교
    @PostMapping("/experiments/compare")
    public ComparisonResponse compare(

            @Valid @RequestBody CompareRequest request
    ) {

        return service.compare(

                request.jobIds()
        );
    }
}
package com.oroptima.backend.controller;

import com.oroptima.backend.dto.DynamicRescheduleRequest;
import com.oroptima.backend.dto.DynamicRevisionDetail;

import com.oroptima.backend.dto.HistoryDtos.PageResponse;

import com.oroptima.backend.repository.DynamicRevisionRepository;

import com.oroptima.backend.service.DynamicRescheduleService;

import org.springframework.http.ResponseEntity;

import org.springframework.web.bind.annotation.*;

import java.net.URI;

@RestController
@RequestMapping("/api")
public class DynamicRescheduleController {

    private final DynamicRescheduleService service;

    public DynamicRescheduleController(

            DynamicRescheduleService service
    ) {

        this.service = service;
    }

    // 최초 이벤트 적용
    @PostMapping("/experiments/{id}/reschedules")
    public ResponseEntity<DynamicRevisionDetail> start(

            @PathVariable("id")
            Long experimentId,

            @RequestBody
            DynamicRescheduleRequest request
    ) {

        return created(

                service.start(
                        experimentId,
                        request
                )
        );
    }

    // 추가 이벤트 적용
    @PostMapping("/reschedules/{id}/events")
    public ResponseEntity<DynamicRevisionDetail> continueFrom(

            @PathVariable("id")
            Long revisionId,

            @RequestBody
            DynamicRescheduleRequest request
    ) {

        return created(

                service.continueFrom(
                        revisionId,
                        request
                )
        );
    }

    // 재스케줄링 상세 조회
    @GetMapping("/reschedules/{id}")
    public DynamicRevisionDetail get(

            @PathVariable("id")
            Long revisionId
    ) {

        return service.get(revisionId);
    }

    // 실험별 재스케줄링 이력
    @GetMapping("/experiments/{id}/reschedules")
    public PageResponse<DynamicRevisionRepository.Summary> list(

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

    private ResponseEntity<DynamicRevisionDetail> created(

            DynamicRevisionDetail result
    ) {

        URI location = URI.create(

                "/api/reschedules/"
                        + result.revisionId()
        );

        return ResponseEntity

                .created(location)

                .body(result);
    }
}
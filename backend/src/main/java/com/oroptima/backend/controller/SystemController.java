package com.oroptima.backend.controller;

import com.oroptima.backend.dto.AlgorithmInfo;
import com.oroptima.backend.dto.HealthResponse;
import com.oroptima.backend.service.SystemService;

import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RestController;

import java.util.List;

@RestController
@RequestMapping("/api/system")
public class SystemController {

    private final SystemService systemService;

    public SystemController(
            SystemService systemService
    ) {

        this.systemService = systemService;
    }

    // 백엔드 상태 조회
    @GetMapping("/health")
    public HealthResponse health() {

        return systemService.getHealth();
    }

    // 알고리즘 목록 조회
    @GetMapping("/algorithms")
    public List<AlgorithmInfo> algorithms() {

        return systemService.getAlgorithms();
    }
}
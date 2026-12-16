package com.oroptima.backend;

import org.junit.jupiter.api.Test;

import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.autoconfigure.web.servlet.AutoConfigureMockMvc;
import org.springframework.test.context.ActiveProfiles;
import org.springframework.test.web.servlet.MockMvc;

import static org.hamcrest.Matchers.hasSize;
import static org.hamcrest.Matchers.hasItem;

import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.get;

import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.jsonPath;
import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.status;

@SpringBootTest
@AutoConfigureMockMvc
@ActiveProfiles("test")
class SystemControllerTest {

    @Autowired
    private MockMvc mockMvc;

    // Test 01: Spring Boot 초기화
    @Test
    void contextLoads() {
    }

    // Test 02: 서버 및 데이터베이스 상태 확인
    @Test
    void healthEndpoint() throws Exception {

        mockMvc.perform(
                        get("/api/system/health")
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.application")
                                .value("oroptima-backend")
                )

                .andExpect(
                        jsonPath("$.status")
                                .value("UP")
                )

                .andExpect(
                        jsonPath("$.version")
                                .value("0.9.0-SNAPSHOT")
                )

                .andExpect(
                        jsonPath("$.engineIntegrated")
                                .value(false)
                )

                .andExpect(
                        jsonPath("$.databaseIntegrated")
                                .value(true)
                );
    }

    // Test 03: 알고리즘 목록 조회
    @Test
    void algorithmsEndpoint() throws Exception {

        mockMvc.perform(
                        get("/api/system/algorithms")
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$", hasSize(8))
                )

                .andExpect(
                        jsonPath("$[*].code", hasItem("fifo"))
                )

                .andExpect(
                        jsonPath("$[*].code", hasItem("spt"))
                )

                .andExpect(
                        jsonPath("$[*].code", hasItem("priority"))
                )

                .andExpect(
                        jsonPath("$[*].code", hasItem("greedy"))
                )

                .andExpect(
                        jsonPath("$[*].code", hasItem("sa"))
                )

                .andExpect(
                        jsonPath("$[*].code", hasItem("ga"))
                )

                .andExpect(
                        jsonPath("$[*].code", hasItem("ga-ls"))
                )

                .andExpect(
                        jsonPath("$[*].code", hasItem("cp-sat"))
                )

                .andExpect(
                        jsonPath("$[0].backendExecutable")
                                .value(false)
                );
    }

    // Test 04: 존재하지 않는 API 요청
    @Test
    void unknownEndpoint() throws Exception {

        mockMvc.perform(
                        get("/api/system/unknown")
                )

                .andExpect(status().isNotFound());
    }
}
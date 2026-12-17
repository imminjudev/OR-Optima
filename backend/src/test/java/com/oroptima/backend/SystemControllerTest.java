package com.oroptima.backend;

import org.junit.jupiter.api.Test;

import org.springframework.beans.factory.annotation.Autowired;

import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.autoconfigure.web.servlet.AutoConfigureMockMvc;

import org.springframework.test.context.ActiveProfiles;
import org.springframework.test.web.servlet.MockMvc;

import static org.hamcrest.Matchers.*;

import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.get;

import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.jsonPath;
import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.status;

@SpringBootTest
@AutoConfigureMockMvc
@ActiveProfiles("test")
class SystemControllerTest {

    @Autowired
    private MockMvc mockMvc;

    @Test
    void contextLoads() {
    }

    @Test
    void healthEndpoint() throws Exception {

        mockMvc.perform(
                        get("/api/system/health")
                )

                .andExpect(
                        status().isOk()
                )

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
                                .value(true)
                )

                .andExpect(
                        jsonPath("$.databaseIntegrated")
                                .value(true)
                );
    }

    @Test
    void algorithmsEndpoint() throws Exception {

        mockMvc.perform(
                        get("/api/system/algorithms")
                )

                .andExpect(
                        status().isOk()
                )

                .andExpect(
                        jsonPath("$", hasSize(9))
                )

                .andExpect(
                        jsonPath(
                                "$[*].code",

                                containsInAnyOrder(
                                        "fifo",
                                        "spt",
                                        "priority",
                                        "greedy",
                                        "sa",
                                        "ga",
                                        "ga-ls",
                                        "robust-sa",
                                        "cp-sat"
                                )
                        )
                )

                .andExpect(
                        jsonPath(
                                "$[*].backendExecutable",
                                everyItem(is(true))
                        )
                );
    }

    @Test
    void unknownEndpoint() throws Exception {

        mockMvc.perform(
                        get("/api/system/unknown")
                )

                .andExpect(
                        status().isNotFound()
                );
    }
}
package com.oroptima.backend.controller;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;
import com.fasterxml.jackson.databind.node.ArrayNode;

import com.oroptima.backend.dto.JobResponse;
import com.oroptima.backend.dto.SolveRequest;

import com.oroptima.backend.entity.DynamicRevision;

import com.oroptima.backend.repository.DynamicRevisionRepository;
import com.oroptima.backend.repository.SchedulingExperimentRepository;
import com.oroptima.backend.repository.ProblemDatasetRepository;

import com.oroptima.backend.service.JobPersistenceService;
import com.oroptima.backend.service.SchedulingService;

import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.Test;

import org.springframework.beans.factory.annotation.Autowired;

import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.autoconfigure.web.servlet.AutoConfigureMockMvc;

import org.springframework.http.MediaType;

import org.springframework.test.context.ActiveProfiles;
import org.springframework.test.web.servlet.MockMvc;

import java.util.UUID;

import static org.assertj.core.api.Assertions.assertThat;

import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.*;

import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.*;

@SpringBootTest
@AutoConfigureMockMvc
@ActiveProfiles("test")
class DynamicRescheduleIntegrationTest {

    @Autowired
    private MockMvc mockMvc;

    @Autowired
    private ObjectMapper mapper;

    @Autowired
    private SchedulingService schedulingService;

    @Autowired
    private JobPersistenceService jobPersistenceService;

    @Autowired
    private DynamicRevisionRepository revisionRepository;

    @Autowired
    private SchedulingExperimentRepository experimentRepository;

    @Autowired
    private ProblemDatasetRepository datasetRepository;

    private Long experimentId;

    private Long datasetId;

    private ObjectNode createProblem() throws Exception {

        ObjectNode document = (ObjectNode) mapper.readTree("""
            {
              "schemaVersion": 1,
              "problem": {
                "id": "DYNAMIC-BACKEND-TEST",
                "horizonMinutes": 300,
                "surgeries": [],
                "rooms": [
                  {
                    "id": "OR1",
                    "fixedEquipment": [],
                    "availability": {
                      "start": 0,
                      "end": 300
                    },
                    "regularEnd": 300,
                    "turnoverMinutes": 10
                  }
                ],
                "surgeons": [
                  {
                    "id": "D1",
                    "specialty": "GeneralSurgery",
                    "availability": {
                      "start": 0,
                      "end": 300
                    },
                    "regularEnd": 300,
                    "limits": {
                      "maxContinuousMinutes": 300,
                      "minBreakMinutes": 10
                    }
                  }
                ],
                "nurses": [
                  {
                    "id": "N1",
                    "availability": {
                      "start": 0,
                      "end": 300
                    },
                    "regularEnd": 300,
                    "limits": {
                      "maxContinuousMinutes": 300,
                      "minBreakMinutes": 10
                    }
                  }
                ],
                "equipment": [
                  {
                    "id": "EQ1",
                    "type": "CArm",
                    "availability": {
                      "start": 0,
                      "end": 300
                    }
                  }
                ],
                "weights": {
                  "idle": 1,
                  "overtime": 3,
                  "electiveWaiting": 2,
                  "emergencyWaiting": 10
                }
              }
            }
            """);

        ObjectNode problem =
                (ObjectNode) document.path("problem");

        problem.put(

                "id",

                "DYNAMIC-BACKEND-" + UUID.randomUUID()
        );

        ArrayNode surgeries =
                (ArrayNode) problem.path("surgeries");

        int[] durations = {40, 50, 30, 30};

        for (int i = 0; i < durations.length; i++) {

            ObjectNode surgery = surgeries.addObject();

            surgery.put("id", "S" + (i + 1));

            surgery.put("name", "Surgery " + (i + 1));

            surgery.put("specialty", "GeneralSurgery");

            surgery.put("priority", "Elective");

            surgery.put("releaseTime", 0);

            surgery.put("estimatedDuration", durations[i]);

            surgery.put("requiredNurses", 1);

            surgery.putArray("requiredFixedEquipment");

            surgery.putArray("requiredMobileEquipment")
                    .add("CArm");
        }

        return document;
    }

    private void createSource(
            boolean complete
    ) throws Exception {

        SolveRequest request = new SolveRequest(

                "fifo",

                10,

                42,

                30,

                1,

                createProblem()
        );

        JobResponse job =
                jobPersistenceService.create(request);

        experimentId = job.jobId();

        datasetId = job.datasetId();

        if (complete) {

            jobPersistenceService.markRunning(experimentId);

            ObjectNode result =
                    schedulingService.solve(request);

            jobPersistenceService.complete(

                    experimentId,

                    result
            );
        }
    }

    private ObjectNode delayRequest() {

        ObjectNode request =
                mapper.createObjectNode();

        request.put("budget", 50);

        request.put("seed", 42);

        request.put("stabilityWeight", 100);

        ObjectNode event =
                request.putObject("event");

        event.put("schemaVersion", 1);

        event.put("type", "surgeryDelay");

        event.put("occurredAt", 20);

        event.put("surgeryId", "S1");

        event.put("additionalMinutes", 10);

        return request;
    }

    private ObjectNode emergencyRequest(int now) {

        ObjectNode request =
                mapper.createObjectNode();

        request.put("budget", 50);

        request.put("seed", 42);

        request.put("stabilityWeight", 100);

        ObjectNode event =
                request.putObject("event");

        event.put("schemaVersion", 1);

        event.put("type", "emergencyArrival");

        event.put("occurredAt", now);

        ObjectNode surgery =
                event.putObject("surgery");

        surgery.put("id", "EM1");

        surgery.put("name", "Emergency Surgery");

        surgery.put("specialty", "GeneralSurgery");

        surgery.put("estimatedDuration", 20);

        surgery.put("requiredNurses", 1);

        surgery.putArray("requiredFixedEquipment");

        surgery.putArray("requiredMobileEquipment")
                .add("CArm");

        return request;
    }

    private JsonNode findEntry(

            JsonNode result,

            String surgeryId
    ) {

        for (JsonNode entry : result.path("schedule")
                .path("entries")) {

            if (surgeryId.equals(
                    entry.path("surgeryId").asText()
            )) {

                return entry;
            }
        }

        throw new AssertionError(
                "Missing surgery: " + surgeryId
        );
    }

    private JsonNode applyFirstDelay() throws Exception {

        String response = mockMvc.perform(

                        post(
                                "/api/experiments/{id}/reschedules",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        delayRequest().toString()
                                )
                )

                .andExpect(status().isCreated())

                .andExpect(header().exists("Location"))

                .andExpect(
                        jsonPath("$.result.verified").value(true)
                )

                .andExpect(
                        jsonPath("$.result.currentTime").value(20)
                )

                .andExpect(
                        jsonPath("$.result.stability.inProgressEndChanges")
                                .value(1)
                )

                .andReturn()
                .getResponse()
                .getContentAsString();

        return mapper.readTree(response);
    }

    // Test 01: 지연 이벤트 이후 응급 이벤트 연속 적용
    @Test
    void applySequentialEvents() throws Exception {

        createSource(true);

        JsonNode first = applyFirstDelay();

        long firstId =
                first.path("revisionId").asLong();

        JsonNode firstResult =
                first.path("result");

        assertThat(
                findEntry(firstResult, "S1")
                        .path("end")
                        .asInt()
        ).isEqualTo(50);

        String response = mockMvc.perform(

                        post(
                                "/api/reschedules/{id}/events",
                                firstId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        emergencyRequest(25).toString()
                                )
                )

                .andExpect(status().isCreated())

                .andExpect(
                        jsonPath("$.parentRevisionId")
                                .value(firstId)
                )

                .andExpect(
                        jsonPath("$.result.currentTime")
                                .value(25)
                )

                .andExpect(
                        jsonPath("$.result.metrics.totalSurgeries")
                                .value(5)
                )

                .andExpect(
                        jsonPath("$.result.affectedSurgeryId")
                                .value("EM1")
                )

                .andReturn()
                .getResponse()
                .getContentAsString();

        JsonNode second =
                mapper.readTree(response);

        JsonNode secondResult =
                second.path("result");

        assertThat(

                secondResult.path("previousSchedule")

        ).isEqualTo(

                firstResult.path("schedule")
        );

        assertThat(

                findEntry(secondResult, "S1")

        ).isEqualTo(

                findEntry(firstResult, "S1")
        );

        mockMvc.perform(

                        get(
                                "/api/reschedules/{id}",
                                second.path("revisionId").asLong()
                        )
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.result.verified")
                                .value(true)
                );

        mockMvc.perform(

                        get(
                                "/api/experiments/{id}/reschedules",
                                experimentId
                        )
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.totalElements")
                                .value(2)
                );

        // 최초 버전이 변경되지 않았는지 확인
        mockMvc.perform(

                        get(
                                "/api/reschedules/{id}",
                                firstId
                        )
                )

                .andExpect(status().isOk())

                .andExpect(
                        jsonPath("$.result.metrics.totalSurgeries")
                                .value(4)
                );
    }

    // Test 02: 진행되지 않은 수술에 대한 지연 거부
    @Test
    void rejectDelayForFutureSurgery() throws Exception {

        createSource(true);

        ObjectNode request = delayRequest();

        ((ObjectNode) request.path("event"))
                .put("surgeryId", "S2");

        mockMvc.perform(

                        post(
                                "/api/experiments/{id}/reschedules",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(request.toString())
                )

                .andExpect(status().isBadRequest());
    }

    // Test 03: 이전 시각 이벤트 거부
    @Test
    void rejectOutOfOrderEvent() throws Exception {

        createSource(true);

        JsonNode first = applyFirstDelay();

        mockMvc.perform(

                        post(
                                "/api/reschedules/{id}/events",
                                first.path("revisionId").asLong()
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        emergencyRequest(19).toString()
                                )
                )

                .andExpect(status().isBadRequest());
    }

    // Test 04: 중복 수술 ID 거부
    @Test
    void rejectDuplicateEmergencyId() throws Exception {

        createSource(true);

        ObjectNode request =
                emergencyRequest(20);

        ((ObjectNode) request.path("event")
                .path("surgery"))
                .put("id", "S1");

        mockMvc.perform(

                        post(
                                "/api/experiments/{id}/reschedules",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(request.toString())
                )

                .andExpect(status().isBadRequest());
    }

    // Test 05: 소수형 시간 입력 거부
    @Test
    void rejectFractionalDelay() throws Exception {

        ObjectNode request = delayRequest();

        ((ObjectNode) request.path("event"))
                .put("additionalMinutes", 2.5);

        mockMvc.perform(

                        post(
                                "/api/experiments/{id}/reschedules",
                                Long.MAX_VALUE
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(request.toString())
                )

                .andExpect(status().isBadRequest());
    }

    // Test 06: 완료되지 않은 실험 거부
    @Test
    void rejectPendingExperiment() throws Exception {

        createSource(false);

        mockMvc.perform(

                        post(
                                "/api/experiments/{id}/reschedules",
                                experimentId
                        )

                                .contentType(
                                        MediaType.APPLICATION_JSON
                                )

                                .content(
                                        delayRequest().toString()
                                )
                )

                .andExpect(status().isConflict());
    }

    @AfterEach
    void cleanup() {

        if (experimentId != null) {

            // 자식 버전부터 삭제하여 외래 키 제약 보존
            for (DynamicRevision revision :

                    revisionRepository
                            .findByExperiment_IdOrderByIdDesc(
                                    experimentId
                            )) {

                revisionRepository.deleteById(
                        revision.getId()
                );
            }

            experimentRepository.deleteById(
                    experimentId
            );
        }

        if (datasetId != null) {

            datasetRepository.deleteById(
                    datasetId
            );
        }
    }
}
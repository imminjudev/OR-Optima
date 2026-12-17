package com.oroptima.backend.repository;

import com.oroptima.backend.entity.DynamicRevision;

import org.springframework.data.domain.Page;
import org.springframework.data.domain.Pageable;

import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.data.jpa.repository.Query;

import org.springframework.data.repository.query.Param;

import java.time.Instant;
import java.util.List;

public interface DynamicRevisionRepository
        extends JpaRepository<DynamicRevision, Long> {

    interface Summary {

        Long getId();

        Long getExperimentId();

        Long getParentRevisionId();

        String getEventType();

        Integer getCurrentTime();

        Double getObjective();

        Double getCombinedObjective();

        Integer getChangedSurgeries();

        Instant getCreatedAt();
    }

    @Query(

        value = """
            SELECT
                d.id AS id,
                d.experiment.id AS experimentId,
                p.id AS parentRevisionId,
                d.eventType AS eventType,
                d.currentTime AS currentTime,
                d.objective AS objective,
                d.combinedObjective AS combinedObjective,
                d.changedSurgeries AS changedSurgeries,
                d.createdAt AS createdAt
            FROM DynamicRevision d
            LEFT JOIN d.parent p
            WHERE d.experiment.id = :experimentId
            ORDER BY d.id DESC
            """,

        countQuery = """
            SELECT COUNT(d)
            FROM DynamicRevision d
            WHERE d.experiment.id = :experimentId
            """
    )
    Page<Summary> findSummaries(

            @Param("experimentId")
            Long experimentId,

            Pageable pageable
    );

    List<DynamicRevision>
    findByExperiment_IdOrderByIdDesc(Long experimentId);
}
package com.oroptima.backend.entity;

import jakarta.persistence.*;

import java.time.Instant;

@Entity
@Table(
        name = "dynamic_revisions",

        indexes = {
                @Index(
                        name = "idx_dynamic_experiment",
                        columnList = "experiment_id"
                ),

                @Index(
                        name = "idx_dynamic_parent",
                        columnList = "parent_revision_id"
                )
        }
)
public class DynamicRevision {

    @Id
    @GeneratedValue(strategy = GenerationType.IDENTITY)
    private Long id;

    @ManyToOne(
            fetch = FetchType.LAZY,
            optional = false
    )
    @JoinColumn(
            name = "experiment_id",
            nullable = false,
            updatable = false
    )
    private SchedulingExperiment experiment;

    @ManyToOne(fetch = FetchType.LAZY)
    @JoinColumn(
            name = "parent_revision_id",
            updatable = false
    )
    private DynamicRevision parent;

    @Column(
            nullable = false,
            length = 32,
            updatable = false
    )
    private String eventType;

    // MySQL CURRENT_TIME 예약어 충돌 방지
    @Column(
            name = "event_time_minutes",
            nullable = false,
            updatable = false
    )
    private int currentTime;

    @Column(nullable = false, updatable = false)
    private double objective;

    @Column(nullable = false, updatable = false)
    private double combinedObjective;

    @Column(nullable = false, updatable = false)
    private int changedSurgeries;

    @Lob
    @Column(
            nullable = false,
            updatable = false,
            columnDefinition = "LONGTEXT"
    )
    private String resultJson;

    @Column(nullable = false, updatable = false)
    private Instant createdAt;

    protected DynamicRevision() {
    }

    public DynamicRevision(

            SchedulingExperiment experiment,

            DynamicRevision parent,

            String eventType,

            int currentTime,

            double objective,

            double combinedObjective,

            int changedSurgeries,

            String resultJson
    ) {

        this.experiment = experiment;

        this.parent = parent;

        this.eventType = eventType;

        this.currentTime = currentTime;

        this.objective = objective;

        this.combinedObjective = combinedObjective;

        this.changedSurgeries = changedSurgeries;

        this.resultJson = resultJson;

        this.createdAt = Instant.now();
    }

    public Long getId() {
        return id;
    }

    public SchedulingExperiment getExperiment() {
        return experiment;
    }

    public DynamicRevision getParent() {
        return parent;
    }

    public String getEventType() {
        return eventType;
    }

    public int getCurrentTime() {
        return currentTime;
    }

    public double getObjective() {
        return objective;
    }

    public double getCombinedObjective() {
        return combinedObjective;
    }

    public int getChangedSurgeries() {
        return changedSurgeries;
    }

    public String getResultJson() {
        return resultJson;
    }

    public Instant getCreatedAt() {
        return createdAt;
    }
}
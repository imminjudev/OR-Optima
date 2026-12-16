package com.oroptima.backend.entity;

import jakarta.persistence.*;

import java.time.Instant;

@Entity
@Table(
        name = "problem_datasets",
        indexes = {
                @Index(
                        name = "idx_dataset_problem_id",
                        columnList = "problem_id"
                )
        }
)
public class ProblemDataset {

    @Id
    @GeneratedValue(strategy = GenerationType.IDENTITY)
    private Long id;

    @Column(
            name = "problem_id",
            nullable = false,
            length = 255,
            updatable = false
    )
    private String problemId;

    @Lob
    @Column(
            nullable = false,
            updatable = false,
            columnDefinition = "LONGTEXT"
    )
    private String problemJson;

    @Column(nullable = false, updatable = false)
    private Instant createdAt;

    protected ProblemDataset() {
    }

    public ProblemDataset(
            String problemId,
            String problemJson
    ) {
        this.problemId = problemId;
        this.problemJson = problemJson;
        this.createdAt = Instant.now();
    }

    public Long getId() {
        return id;
    }

    public String getProblemId() {
        return problemId;
    }

    public String getProblemJson() {
        return problemJson;
    }

    public Instant getCreatedAt() {
        return createdAt;
    }
}
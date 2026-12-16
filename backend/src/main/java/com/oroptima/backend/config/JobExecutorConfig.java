package com.oroptima.backend.config;

import com.oroptima.backend.service.JobPersistenceService;

import org.springframework.boot.ApplicationRunner;

import org.springframework.context.annotation.Bean;
import org.springframework.context.annotation.Configuration;

import org.springframework.scheduling.concurrent.ThreadPoolTaskExecutor;

@Configuration
public class JobExecutorConfig {

    @Bean("schedulingJobExecutor")
    public ThreadPoolTaskExecutor schedulingJobExecutor() {

        ThreadPoolTaskExecutor executor =
                new ThreadPoolTaskExecutor();

        // 작업 실행 스레드 수
        executor.setCorePoolSize(1);

        executor.setMaxPoolSize(1);

        // 최대 대기 작업 수
        executor.setQueueCapacity(8);

        executor.setThreadNamePrefix(
                "oroptima-job-"
        );

        executor.setWaitForTasksToCompleteOnShutdown(
                false
        );

        executor.setAwaitTerminationSeconds(10);

        return executor;
    }

    // 서버 재시작 시 중단된 작업 정리
    @Bean
    public ApplicationRunner recoverInterruptedJobs(
            JobPersistenceService persistenceService
    ) {

        return args ->
                persistenceService.recoverInterruptedJobs();
    }
}
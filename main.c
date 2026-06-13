#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>

extern char **environ;

void parse_and_run_command(char *line) {
    char *cmd_args[100];
    int arg_count = 0;
    
    char *tok = strtok(line, " \t\n\r\f\v");
    while (tok != NULL) {
        cmd_args[arg_count++] = tok;
        tok = strtok(NULL, " \t\n\r\f\v");
    }
    cmd_args[arg_count] = NULL;

    if (arg_count == 0) {
        fprintf(stderr, "Invalid command\n");
        return;
    }

    if (strcmp(cmd_args[0], "exit") == 0) {
        exit(0);
    }

    // PRE-EXECUTION VALIDATION PASS
    // 1. Check for dangling top-level pipes
    if (strcmp(cmd_args[0], "|") == 0 || strcmp(cmd_args[arg_count-1], "|") == 0) {
        fprintf(stderr, "Invalid command\n");
        return;
    }

    // 2. Validate syntax for each individual pipeline stage
    int stage_start = 0;
    while (stage_start < arg_count) {
        int word_count = 0;
        int i = stage_start;
        
        while (i < arg_count && strcmp(cmd_args[i], "|") != 0) {
            if (strcmp(cmd_args[i], "<") == 0 || strcmp(cmd_args[i], ">") == 0) {
                // Operator must be followed by a valid file target
                if (i + 1 >= arg_count || 
                    strcmp(cmd_args[i+1], "|") == 0 || 
                    strcmp(cmd_args[i+1], "<") == 0 || 
                    strcmp(cmd_args[i+1], ">") == 0) {
                    fprintf(stderr, "Invalid command\n");
                    return;
                }
                i += 2; // Skip operator and file
            } else {
                word_count++;
                i++;
            }
        }
        
        // A stage must have at least one executable/argument
        if (word_count == 0) {
            fprintf(stderr, "Invalid command\n");
            return;
        }
        
        stage_start = i + 1; // Move past the '|'
    }

    // EXECUTION PHASE
    int stages[50];
    int stage_count = 0;
    stages[stage_count++] = 0;

    // Identify pipeline stages and insert NULLs
    for (int i = 0; i < arg_count; i++) {
        if (strcmp(cmd_args[i], "|") == 0) {
            cmd_args[i] = NULL;
            stages[stage_count++] = i + 1;
        }
    }

    int pipes[50][2];
    for (int i = 0; i < stage_count - 1; i++) {
        if (pipe(pipes[i]) < 0) {
            perror("pipe failed");
            return;
        }
    }

    pid_t pids[50];

    for (int i = 0; i < stage_count; i++) {
        pid_t pid = fork();
        if (pid < 0) {
            perror("fork failed");
            return;
        }
        
        if (pid == 0) {
            if (i > 0) dup2(pipes[i-1][0], STDIN_FILENO);
            if (i < stage_count - 1) dup2(pipes[i][1], STDOUT_FILENO);

            for (int j = 0; j < stage_count - 1; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }

            char *args[100];
            int idx = 0;
            int k = stages[i];
            
            while (cmd_args[k] != NULL) {
                if (strcmp(cmd_args[k], "<") == 0) {
                    int fd = open(cmd_args[k+1], O_RDONLY);
                    if (fd < 0) {
                        fprintf(stderr, "No such file or directory\n");
                        exit(1);
                    }
                    dup2(fd, STDIN_FILENO);
                    close(fd);
                    k += 2;
                } else if (strcmp(cmd_args[k], ">") == 0) {
                    int fd = open(cmd_args[k+1], O_WRONLY | O_CREAT | O_TRUNC, 0644);
                    if (fd < 0) {
                        fprintf(stderr, "open failed\n");
                        exit(1);
                    }
                    dup2(fd, STDOUT_FILENO);
                    close(fd);
                    k += 2;
                } else {
                    args[idx++] = cmd_args[k++];
                }
            }
            args[idx] = NULL;

            if (access(args[0], F_OK) != 0) {
                fprintf(stderr, "No such file or directory\n");
                exit(1);
            }

            execve(args[0], args, environ);
            perror("execve failed");
            exit(1);
        } else {
            pids[i] = pid;
        }
    }

    for (int i = 0; i < stage_count - 1; i++) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }

    for (int i = 0; i < stage_count; i++) {
        int status;
        waitpid(pids[i], &status, 0);
        if (WIFEXITED(status)) {
            printf("exit status: %d\n", WEXITSTATUS(status));
        }
    }
}

int main(void) {
    char line[1024];

    while (1) {
        printf("> ");
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL)
            break;
        line[strcspn(line, "\n")] = '\0'; // Remove trailing newline
        parse_and_run_command(line);
    }

    return 0;
}
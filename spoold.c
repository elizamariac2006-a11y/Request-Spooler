#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <stdbool.h>
#include <time.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/stat.h>

struct job {
  pid_t pid;
  char request_name[300];
  time_t start_time;
  int timeout;
  int active;
  
};
struct job active_jobs[4096] = {0};
volatile sig_atomic_t drain_state = 0; //0, 1, 2

void handle_signal(int sig) {
  if(sig == SIGINT || sig == SIGTERM) {
    if(drain_state == 0) {
      drain_state = 1;
    } else if(drain_state == 1) {
      drain_state = 2;
    }
  }
}

int main() {
//  mkdir("spool/inbox", 0777);
//  mkdir("spool/work", 0777);
//  printf("Sanatate numai bile");

  mkfifo("spool/control.fifo", 0666);
  signal(SIGINT, handle_signal);
  signal(SIGTERM, handle_signal);
  
  int maximum_children = 1;

  while(1) {
    //citesc din fifo
    int fifo_fd = open("spool/control.fifo", O_RDONLY | O_NONBLOCK); //citesc da n astept sa vina de citit ca sa nu mi blochhze proc
    if(fifo_fd != -1) {
      char fifo_content[128] = {0};
      ssize_t r = read(fifo_fd, fifo_content, sizeof(fifo_content) - 1);
      if(r > 0) {
        int new_scale = 0;
        if(sscanf(fifo_content, "scale %d", &new_scale) == 1 && 
                                                   new_scale > 0) {
          maximum_children = new_scale;
          printf("Scaled to %d\n", maximum_children);
          fflush(stdout);
        }
      }  
      close(fifo_fd);
    }


    time_t current_time = time(NULL);
    for(int i = 0; i < 4096; i++) {
      if(active_jobs[i].active) {
        int status;
        pid_t res = waitpid(active_jobs[i].pid, &status, WNOHANG);
        
        if(res > 0) { 
          if(WIFSIGNALED(status)) {
            int sig = WTERMSIG(status);
            char status_path[400]; 
            snprintf(status_path, sizeof(status_path), "spool/status/%s.%d.status", active_jobs[i].request_name, active_jobs[i].pid);

            char request_content[4096] = {0};
            char work_file_path[512];
            snprintf(work_file_path, sizeof(work_file_path), "spool/work/%s", active_jobs[i].request_name);

            FILE* work_f = fopen(work_file_path, "r");
            if(work_f) {
              ssize_t bytes_read = fread(request_content, 1, sizeof(request_content) - 1, work_f);
              request_content[bytes_read] = '\0';
              fclose(work_f);
            }  
            
            FILE *f = fopen(status_path, "w");
            if(f) {
              if(sig == SIGTERM || sig == SIGKILL) {
                fprintf(f, "status: TIMEOUT\npid: %d\nppid: %d\n--request--\n%s\n", active_jobs[i].pid, getpid(), request_content);
              } else {
                fprintf(f, "status: ERROR signal%d\npid: %d\nppid: %d\n--request--\n%s\n", sig, active_jobs[i].pid, getpid(), request_content); 
              }
              
              fclose(f);
            }
          }
                    
          char remove_path[512];
          snprintf(remove_path, sizeof(remove_path), "spool/work/%s", active_jobs[i].request_name);
          unlink(remove_path);

          active_jobs[i].active = 0;
        } else if(res == 0) {//returna 0 daca n a term
          if((current_time - active_jobs[i].start_time) > active_jobs[i].timeout) {
            kill(active_jobs[i].pid, SIGTERM);  //semnalez
            
            if((current_time - active_jobs[i].start_time) > active_jobs[i].timeout + 2) {
              kill(active_jobs[i].pid, SIGKILL);
            }
          }
        }
      }
    }

    DIR *directory = opendir("./spool/inbox");
    if(directory == NULL) {
        printf("Error ar opening the inbox directory");
        fflush(stdout);
        continue;
    }

    struct dirent* entry_from_directory;
    
    if(drain_state == 0) {
      while( (entry_from_directory = readdir(directory)) != NULL) {
        if(strcmp(entry_from_directory->d_name, ".") == 0 || strcmp(entry_from_directory->d_name, "..") == 0) {
          continue;
        }
      
        char *last_characters = strrchr(entry_from_directory->d_name, '.');
        if(last_characters != NULL && (strcmp(last_characters, ".request") == 0)) {
          char initial_path[270];
          char final_path[270];
          snprintf(initial_path, 270, "./spool/inbox/%s", entry_from_directory->d_name);
          snprintf(final_path, 270, "./spool/work/%s", entry_from_directory->d_name);
         
          if(rename(initial_path, final_path) == 0) {
            printf("claimed %s\n", entry_from_directory->d_name);
            fflush(stdout);
          }
        }
      }
      closedir(directory);
    }

    DIR* work_dir = opendir("./spool/work");
    if(work_dir == NULL) {
      printf("Error ar opening the inbox directory");
      fflush(stdout);
      continue;
    }

    while( (entry_from_directory = readdir(work_dir)) != NULL) {
      if(strcmp(entry_from_directory->d_name, ".") == 0 || strcmp(entry_from_directory->d_name, "..") == 0) {
        continue;
      }

      char *last_characters = strrchr(entry_from_directory->d_name, '.');
      if(last_characters != NULL && (strcmp(last_characters, ".request") == 0)) {
//        char initial_path[270];
//        char final_path[270];
//        snprintf(initial_path, 270, "./spool/inbox/%s", entry_from_directory->d_name);
//        snprintf(final_path, 270, "./spool/work/%s", entry_from_directory->d_name);
//         
//        if(rename(initial_path, final_path) == 0) {
//           printf("claimed %s\n", entry_from_directory->d_name);
//           fflush(stdout);

           //deci in check e timeout - setez sau pun o valoare default daca n am specficat
         int already_running = 0;
         for(int j = 0; j < 4096; j++) {
           if(active_jobs[j].active &&  strcmp(active_jobs[j].request_name, entry_from_directory->d_name) == 0) {
             already_running = 1;
             break;
           } 
         }

         if(already_running) {
           continue; 
         }
         
         int current_active_jobs = 0;
         for(int j = 0; j < 4096; j++) {
           if(active_jobs[j].active) {
             current_active_jobs++;
           }
         }

         if(current_active_jobs >= maximum_children) {
           break;
         }
         char final_path[300];
         snprintf(final_path, sizeof(final_path), "./spool/work/%s", entry_from_directory->d_name);

         int request_timeout = 10;
         FILE* request_check_t = fopen(final_path, "r");
         if(request_check_t) {
           char request_line[300];
           while(fgets(request_line, 300, request_check_t)) {
             if(strncmp(request_line, "timeout", 7) == 0) {
               int time = 0;
               if(sscanf(request_line, "timeout %d", &time) == 1) {
                 //am ceva de genu timeout 5 sau timeout 15
                 request_timeout = time;
               }
             }
           } 
             
           fclose(request_check_t);
         }

         int pipe_fd[2];
         if(pipe(pipe_fd) < 0) {
           printf("Eroare la creearea pipe ului! Current request: %s\n", entry_from_directory->d_name);
           fflush(stdout);
           continue;
         }
           
         pid_t pid = fork();
         if(pid < 0) {
           printf("Eroare la fork! Current request: %s\n", entry_from_directory->d_name);
           close(pipe_fd[0]);
           close(pipe_fd[1]);
           continue;
         }

         if(pid == 0) { //sunt in copil, deci fac alea de  status
           close(pipe_fd[1]); //doar citesc nu scriu - ce nu se fol trb sa inchid
             
           char request_info[4096] = {0};
           ssize_t total_char_read = 0;
           ssize_t char_read_now = 0;
           bool got_error = false;
             
           while((char_read_now = read(pipe_fd[0], request_info + total_char_read, sizeof(request_info) - total_char_read - 1)) > 0) {
              total_char_read += char_read_now;
           }
           close(pipe_fd[0]); //am terminat de citit n are rost sa las deschis

           int request_info_len = strlen(request_info);
           int current_step = 0;
           char command_line[4096] = {0};
           int req_info_index, cmd_line_index;
           req_info_index = cmd_line_index = 0;

           char tmp_status_path[300], final_status_path[300];
           snprintf(final_status_path, 300, "spool/status/%s.%d.status", entry_from_directory->d_name, getpid());
           snprintf(tmp_status_path, 300, "spool/status/%s.%d.status.tmp", entry_from_directory->d_name, getpid());
           
           while(req_info_index < request_info_len && !got_error) {
             if(request_info[req_info_index] == '\n') { //etc etc \n - am comanda de executat(fara \n)
               command_line[cmd_line_index] = '\0';
                 
               if(strncmp(command_line, "timeout", 7) == 0) {
                 //nu procesez liniile de genul timeout x
                 req_info_index++;
                 cmd_line_index = 0;
                 continue;
               }

               if(strlen(command_line) == 0) {
                  req_info_index++;
                  cmd_line_index = 0;
                  continue;
                }
                 
               current_step++;

               FILE* f_tmp = fopen(tmp_status_path, "w");
               if(f_tmp) {
                 fprintf(f_tmp, "status: RUNNING \nstep: %d %s\npid: %d\nppid: %d\n--request--\n%s\n",current_step, command_line, getpid(), getppid(), request_info);
                 fclose(f_tmp);
                   rename(tmp_status_path, final_status_path);
                 }

                 pid_t pid_2;
                 pid_2 = fork();
                 if(pid_2 < 0) {
                 printf("Eroare la fork in copil! Current request: %s\n", entry_from_directory->d_name);

                 f_tmp = fopen(tmp_status_path, "w");
                 if(f_tmp) {
                   fprintf(f_tmp, "status: STOPPED\nstep: %d %s\npid: %d\nppid: %d\n--request--\n%s\n", current_step, command_line, getpid(), getppid(), request_info);
                   fclose(f_tmp);
                   rename(tmp_status_path, final_status_path);
                 }
               }
               
               if(pid_2 == 0) { //copilul copilului - aici execut linia din request
                 //trebuie sa impart cuvintele ca sa trimit la execvp
                 char* arguments[100];
                 int i = 0;
                 char *token = strtok(command_line, " \t\n");
                 while(token != NULL && i < 100) {
                   arguments[i] = token;
                   i++;
                   token = strtok(NULL, " \t\n");
                 }
                 arguments[i] = NULL;
                 
                 execvp(arguments[0], arguments);
                 printf("Eroare la execvp! Current request: %s\n", entry_from_directory->d_name);
                 exit(5);
               } else { //sunt in parinte
                 int status_code;
                 waitpid(pid_2, &status_code, 0);

                 if(!WIFEXITED(status_code) || (WEXITSTATUS(status_code) != 0)) {
                   f_tmp = fopen(tmp_status_path, "w");
                   if(f_tmp) {
                     fprintf(f_tmp, "status: ERROR\nstep: %d %s\npid: %d\nppid: %d\n--request--\n%s\n", current_step, command_line, getpid(), getppid(), request_info);
                     fclose(f_tmp);
                     rename(tmp_status_path, final_status_path);
                     got_error = true;
                   }
                 } 
                  
                 req_info_index++;
                 cmd_line_index = 0;
               }
             } else { //n am \n, adaug la command line
               command_line[cmd_line_index] = request_info[req_info_index];
               cmd_line_index++;
               req_info_index++;
             }
           }

           FILE* f_tmp = fopen(tmp_status_path, "w");
           if(f_tmp) {
             if(got_error) {
               fprintf(f_tmp, "status: ERROR\nstep: %d %s\npid: %d\nppid: %d\n--request--\n%s\n", current_step, command_line, getpid(), getppid(), request_info);
             } else {
               fprintf(f_tmp, "status: DONE\nstep: %d %s\npid: %d\nppid: %d\n--request--\n%s\n", current_step, command_line, getpid(), getppid(), request_info);
             }
             fclose(f_tmp);
             rename(tmp_status_path, final_status_path);
           }

           char remove_path[512];
           snprintf(remove_path, sizeof(remove_path), "spool/work/%s", entry_from_directory->d_name);
           unlink(remove_path);

           exit(0);
         } else { //sunt in parinte - scriu info in pipe pt copil
           close(pipe_fd[0]); //el doar scrie, nu citeste
             
           FILE* request_file = fopen(final_path, "r");
           if(request_file != NULL) {
             char buffer[4096];
             ssize_t char_read;
             while((char_read = fread(buffer, 1, sizeof(buffer), request_file)) > 0) {
               write(pipe_fd[1], buffer, char_read);
             }
             fclose(request_file);
           } else {
             printf("Eroare la citirea din file-ului de request! Current request: %s\n", entry_from_directory->d_name);
           }
           close(pipe_fd[1]);

           for(int j = 0; j < 4096; j++) { 
             if(!active_jobs[j].active) {
               active_jobs[j].pid = pid;
               strcpy(active_jobs[j].request_name, entry_from_directory->d_name);
               active_jobs[j].timeout = request_timeout;
               active_jobs[j].active = 1; 
               active_jobs[j].start_time = time(NULL);
               break;
             }
           }
         }
       } 
     }
    closedir(work_dir);

    if(drain_state > 0) {
      //deci la 1 e primul ctrlc si dau mesajul ala si las sa se termine copii
      //la 2 opresc tot
      int active_children_count = 0;

      for(int j = 0; j < 4096; j++) {
        if(active_jobs[j].active) {
          active_children_count++;
        }
      }

      if(drain_state == 1) {
        printf("draining %d running, so no new request accepted!\n", active_children_count);
        fflush(stdout);
      } else if(drain_state == 2) {
        printf("aborting all requests\n");
        fflush(stdout);
        
        for(int j = 0; j < 4096; j++) {
          if(active_jobs[j].active) {
            kill(active_jobs[j].pid, SIGTERM);
          }
        }

        active_children_count = 0;
      }

      if(active_children_count == 0) { //deci ies cand am astia 0
        break;
      }
    }
       
    sleep(1);
  }
  return 0;
}

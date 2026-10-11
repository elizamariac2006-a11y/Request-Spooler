#include <stdlib.h>
#include <stdio.h>
#include<string.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/wait.h>

int main() {
//  mkdir("spool/inbox", 0777);
//  mkdir("spool/work", 0777);
//  printf("Sanatate numai bile");
  while(1) {
    DIR *directory = opendir("./spool/inbox");
    if(directory == NULL) {
        printf("Error ar opening the inbox directory");
        return 2;
    }
    
    struct dirent* entry_from_directory;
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

           int pipe_fd[2];
           if(pipe(pipe_fd) < 0) {
             printf("Eroare la creearea pipe ului! Current request: %s\n", entry_from_directory->d_name);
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
             while((char_read_now = read(pipe_fd[0], request_info + total_char_read, 
                             sizeof(request_info) - total_char_read - 1)) > 0) {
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
           
             while(req_info_index < request_info_len) {
               if(request_info[req_info_index] == '\n') { //etc etc \n - am comanda de executat(fara \n)
                 command_line[cmd_line_index] = '\0';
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
               fprintf(f_tmp, "status: DONE\nstep: %d %s\npid: %d\nppid: %d\n--request--\n%s\n", current_step, command_line, getpid(), getppid(), request_info);
               fclose(f_tmp);
               rename(tmp_status_path, final_status_path);
             }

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
           }
        } else {
           printf("Eroare la rename pt %s\n", entry_from_directory->d_name);
        }
      }
    }
    
    closedir(directory);
    while (waitpid(-1, NULL, WNOHANG) > 0); //nu am copii
    sleep(1); //1000 milisecunde = 1 secunda
  }
  return 0;
}

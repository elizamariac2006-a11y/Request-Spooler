#include <stdlib.h>
#include <stdio.h>
#include<string.h>
#include <dirent.h>
#include <unistd.h>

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
        }
        else {
           printf("Eroare la rename pt %s\n", entry_from_directory->d_name);
        }
      }
    }
    
    closedir(directory);
    sleep(1); //1000 milisecunde = 1 secunda
  }
  return 0;
}

#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define CLIENT_BUFF_SIZE 1024
#define SERVER_BUFF_SIZE 1024


int cut(const char *e, char **s1, char **s2) {

    if (e == NULL || s1 == NULL || s2 == NULL){
        return -1;
    }

    const char *p_end = strchr(e,'\0');
    const char *p_mid = strchr(e,':');
    if (p_mid == NULL) {
        int h_len = strlen(e);

        char *host = malloc(sizeof(char)*h_len+1);
        if (host == NULL) {
            return -1;
        }
       
        for (int i = 0; i<h_len; i++) {
            host[i] = e[i];
        } 
        host[h_len] = '\0';
        
        *s1 = host;
        *s2 = NULL;
        return 0;
    } 

    int h_len = p_mid-e;
    int p_len = p_end-(p_mid+1);
    char *host = malloc(sizeof(char)*(h_len+1));
    if (host == NULL) {
        return -1;
    }
               
    char *port = malloc(sizeof(char)*(p_len+1));
     if (port == NULL) {
        free(host);
        return -1;
    }
    
    for (int i = 0; i<h_len; i++) {
        host[i] = e[i];
    } 
    host[h_len] = '\0';

    for (int i = 0; i<p_len; i++) {
        port[i] = e[h_len+1+i];
    } 
    port[p_len] = '\0';

    *s1 = host;
    *s2 = port;
    return 0;
}

int main(int argc, char *argv[]){
    char *host = NULL;
    char *port = NULL;
    
    struct addrinfo *result = NULL; 
    struct addrinfo *rp = NULL;
    int socketfd;
    
    int pos = 0;
    char *help = "Syntax : \n\t./isock -t example.com:80 ./script1 ./script2 ...\n";

    for (int i = 1; i<argc; i++) {
        if (strcmp(argv[i], "-t") == 0 && i+1 < argc) {
            pos = i;
        }
    }

    if (pos == 0) {
        printf("%s\n", help);
        return EXIT_FAILURE;
    }

    int err = cut(argv[pos+1], &host, &port);
    if (err == -1) {
        return EXIT_FAILURE;
    }
    
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;       // IPv4
    hints.ai_socktype = SOCK_STREAM; // TCP

    int ret = getaddrinfo(host, port, &hints, &result);
    if (ret != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(ret));
        exit(EXIT_FAILURE);
    }
    
    for (rp = result; rp != NULL; rp = rp->ai_next) {
        socketfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
       
        if (socketfd == -1) {
            continue;
        }
        if (connect(socketfd, rp->ai_addr, rp->ai_addrlen) == 0) {
            break;
        }
        close(socketfd);
    }
    freeaddrinfo(result); 
    
    if (rp == NULL) {               
        fprintf(stderr, "Could not connect\n");
        exit(EXIT_FAILURE);
    }

    char serv_resp[SERVER_BUFF_SIZE];
    ssize_t n = recv(socketfd, serv_resp, sizeof(serv_resp) - 1, 0);
    if (n > 0 && (size_t)n < sizeof(serv_resp)) { //&& (size_t)n < sizeof(serv_resp) for safety
        serv_resp[n] = '\0';
        printf("\n%s\n\n",serv_resp);
    } else if (n == 0) {
        printf("Connexion down\n");
    } else {
        perror("Error recv < 0");
    }

    int pipe_in[2];
    if (pipe(pipe_in) == -1 ) {
        perror("pipe in");
        close(socketfd);
        return EXIT_FAILURE;
    }

    int pipe_out[2];
    if (pipe(pipe_out) == -1) {
        perror("pipe out");
        close(socketfd);
        return EXIT_FAILURE;
    }

    pid_t cpid = fork(); 
    if (cpid == -1){
        perror("fork");
        close(socketfd);
        return EXIT_FAILURE;
    } 

    if (cpid == 0){ // Child
        close(socketfd);
        close(pipe_in[1]);
        close(pipe_out[0]);

        if (dup2(pipe_in[0],STDIN_FILENO) == -1 || dup2(pipe_out[1],STDOUT_FILENO) == -1) {
            perror("dup2");
            _exit(EXIT_FAILURE);
        }

        close(pipe_in[0]);
        close(pipe_out[1]);

        execlp("./script", "./script", NULL);
        perror("execlp");
        _exit(EXIT_FAILURE);

    } // End child

    close(pipe_in[0]);
    close(pipe_out[1]);

    ssize_t nwrite = write(pipe_in[1], serv_resp, (size_t)n);
    if (nwrite < 0) {
        perror("write");
    } 

    close(pipe_in[1]); // stopping child to read 
    char client_resp[CLIENT_BUFF_SIZE];
    
    ssize_t nread = read(pipe_out[0], client_resp, sizeof(client_resp));
    if (nread < 0){
        perror("read");
    }

    ssize_t nsent = send(socketfd, client_resp, sizeof(client_resp), 0);
    if (nsent < 0) {
        perror("send");
    }

    char buf[SERVER_BUFF_SIZE];
    ssize_t n2 = recv(socketfd, buf, sizeof(buf) - 1, 0);
    if (n2 > 0) {
        buf[n2] = '\0';
        printf("%s\n", buf);
    }


    close(socketfd);
    close(pipe_out[0]);
    free(host);
    free(port);
    return EXIT_SUCCESS;
}
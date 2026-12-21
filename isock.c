#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <errno.h>
#include <sys/wait.h>

#define CLIENT_BUFF_SIZE 1024
#define SERVER_BUFF_SIZE 1024

typedef int my_pipe_t[2];

static void close_fd(int *fd) {
    if (fd != NULL && *fd >= 0) {
        close(*fd);
        *fd = -1;
    }
}

static int cut(const char *e, char **s1, char **s2) {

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

    char *help = "Syntax : \n\t./isock -t example.com:80 ./script1 ./script2 ...\n";
    int status = EXIT_FAILURE;
    if (argc < 4) {
        fprintf(stderr, "%s\n", help);
        return status;
    }
    
    int last_errno = 0;

    char *host = NULL;
    char *port = NULL;

    my_pipe_t *pipe_tab = NULL;
    pid_t *cpid_tab = NULL;
    char **script_tab = NULL;
   
    struct addrinfo *result = NULL; 
    struct addrinfo *rp = NULL;
    int socketfd = -1;
  

    int pos = 0;
    int occ = 0;
    for (int i = 1; i<argc; i++) {
        if (strcmp(argv[i], "-t") == 0) {
            occ++;
            pos = i;
        }
    }

    
    if (occ != 1 || pos == argc-1) {
        fprintf(stderr, "%s\n", help);
        return status;
    }

    int n_script = argc-3;
    script_tab = malloc(sizeof(char*)*(size_t)n_script);
    if (script_tab == NULL) {
        perror("isock: malloc");
        goto cleanup;
    }

    int j = 0;
    for (int i = 1; i<argc; i++){
        if (i != pos && i != pos+1) {
            script_tab[j] = argv[i];
            j++;
        }
    }

    int err = cut(argv[pos+1], &host, &port);
    if (err == -1) {
        goto cleanup;
    }
    
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;       // IPv4
    hints.ai_socktype = SOCK_STREAM; // TCP

    int ret = getaddrinfo(host, port, &hints, &result);
    if (ret != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(ret));
        goto cleanup;
    }
    
    for (rp = result; rp != NULL; rp = rp->ai_next) {
        socketfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
       
        if (socketfd == -1) {
            last_errno = errno;
            continue;
        }
        if (connect(socketfd, rp->ai_addr, rp->ai_addrlen) == 0) {
            break;
        }
        last_errno = errno;
        close_fd(&socketfd);
    }
    freeaddrinfo(result); 
    
    if (rp == NULL) {               
        if (last_errno != 0) {
            fprintf(stderr, "isock: connect: %s\n", strerror(last_errno));
        } else {
            fprintf(stderr, "isock: could not connect\n");
        }
        goto cleanup;
    }


    int n_pipe = n_script+1;
    pipe_tab = malloc(sizeof(my_pipe_t)*(size_t)n_pipe);
    if (pipe_tab == NULL) {
        perror("isock : malloc");
        goto cleanup;
    }

    for (int i = 0; i<n_pipe; i++) {
        pipe_tab[i][0] = -1;
        pipe_tab[i][1] = -1;
        if (pipe(pipe_tab[i]) == -1 ) {
            perror("isock: pipe");
            goto cleanup;
        }
    }

    cpid_tab = calloc((size_t)n_script, sizeof(pid_t));
    if (cpid_tab == NULL) {
        perror("isock: calloc");
        goto cleanup;
    }

    for (int i = 0; i<n_script; i++) {

        pid_t cpid = fork(); 
        if (cpid == -1){
            perror("fork");
            goto cleanup;
        } 

        if (cpid == 0){ // Child
            close_fd(&socketfd);

            if (dup2(pipe_tab[i][0],STDIN_FILENO) == -1 || dup2(pipe_tab[i+1][1],STDOUT_FILENO) == -1) {
                perror("dup2");
                _exit(EXIT_FAILURE);
            }

            for (int i = 0; i<n_pipe; i++){
                close_fd(&pipe_tab[i][0]);
                close_fd(&pipe_tab[i][1]);
            }

            execlp(script_tab[i], script_tab[i], NULL);
            perror("execlp");
            _exit(EXIT_FAILURE);

        } // End child

        cpid_tab[i] = cpid;
    }

    for (int i = 0; i<n_pipe; i++){
        if (i == 0) {
            close_fd(&pipe_tab[i][0]);
        } else if (i == n_pipe-1) {
            close_fd(&pipe_tab[i][1]);
        } else {
            close_fd(&pipe_tab[i][0]);
            close_fd(&pipe_tab[i][1]);
        }
    }


    char serv_resp[SERVER_BUFF_SIZE];
    ssize_t n = recv(socketfd, serv_resp, sizeof(serv_resp) - 1, 0);
    if (n > 0 && (size_t)n < sizeof(serv_resp)) { //&& (size_t)n < sizeof(serv_resp) for safety
        serv_resp[n] = '\0';
        printf("\n%s\n\n",serv_resp);
    } else if (n == 0) {
        fprintf(stderr, "isock: connection closed by peer during handshake\n");
        goto cleanup;
    } else {
        perror("isock: recv");
        goto cleanup;
    }

    ssize_t nwrite = write(pipe_tab[0][1], serv_resp, (size_t)n);
    if (nwrite < 0) {
        perror("write");
        goto cleanup;
    } 

    close_fd(&pipe_tab[0][1]); // stopping child to read 
    char client_resp[CLIENT_BUFF_SIZE];
    
    ssize_t nread = read(pipe_tab[n_pipe-1][0], client_resp, sizeof(client_resp));
    if (nread < 0){
        perror("isock: read");
        goto cleanup;
    }
    if (nread == 0) {
        fprintf(stderr, "isock: script produced no output\n");
        goto cleanup;
    }

    ssize_t nsent = send(socketfd, client_resp, sizeof(client_resp), 0);
    if (nsent < 0) {
        perror("isock: send");
        goto cleanup;
    }

    char buf[SERVER_BUFF_SIZE];
    ssize_t n2 = recv(socketfd, buf, sizeof(buf) - 1, 0);
    if (n2 > 0) {
        buf[n2] = '\0';
        printf("%s\n", buf);
    } else if (n2 == 0) {
        fprintf(stderr, "isock: connection closed by peer before final response\n");
        goto cleanup;
    } else {
        perror("isock: recv");
        goto cleanup;
    }


    status = EXIT_SUCCESS;
    cleanup:
        close_fd(&socketfd);

        if (pipe_tab != NULL) {
            for (int i = 0; i<n_pipe; i++){
                close_fd(&pipe_tab[i][0]);
                close_fd(&pipe_tab[i][1]);
            }
        }
        
        if (cpid_tab != NULL) {
            for (int i = 0; i<n_script; i++) {
                if (cpid_tab[i] <= 0) { // skip in case of -1 ADD 0 because of calloc
                    continue;
                }
                pid_t werr = waitpid(cpid_tab[i], NULL, 0);
                if (werr == -1) {
                    perror("isock : waitpid");
                }
            }
        }
       
        free(pipe_tab);
        free(cpid_tab);
        free(script_tab);
        free(host);
        free(port);

    return status;
}
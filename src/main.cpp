#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/epoll.h>

using namespace std;
int main(){
  cout << unitbuf;
  cerr << unitbuf;
  int sock = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
  if(sock == -1){
    cerr << "cannot create a socket\n";
    return -1;
  }

  int reuse = 1;
  if(setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0){
    cerr << "setsockopt failed\n";
    return 1;
  }

  struct sockaddr_in hint;
  hint.sin_family = AF_INET;
  hint.sin_port = htons(6379);
  hint.sin_addr.s_addr = htonl(INADDR_ANY);

  if(bind(sock, (struct sockaddr*) &hint, sizeof(hint)) == -1){
    cerr << "cannot bind to socket\n";
    return -2;
  }

  int connectionbacklog = 5;
  if(listen(sock, connectionbacklog) == -1){
    cerr << "failer to listen\n";
    return -3;
  }
  int epoll_fd = epoll_create1(0);
  if(epoll_fd == -1){
    cerr << "error in creating epoll\n";
    return -4;
  }

  struct epoll_event event;
  event.events = EPOLLIN;
  event.data.fd = sock;
  int sock_epoll = epoll_ctl(epoll_fd, EPOLL_CTL_ADD, sock, &event);
  
  int MAX_EVENT = 1000;
  struct epoll_event events[MAX_EVENT];

  while(true){
    int no_of_events = epoll_wait(epoll_fd, events, MAX_EVENT, -1);

    for(int i = 0; i < no_of_events; i++){

      int fd = events[i].data.fd;
      if(fd == sock){
        struct sockaddr_in client;
        socklen_t clientlen = sizeof(client);
        int clientsocket = accept4(sock,(struct sockaddr*) &client, &clientlen, SOCK_NONBLOCK);
        if(clientsocket == -1){
          cerr << "failed to accept the connection\n";
          continue;
        }
        struct epoll_event event;
        event.events = EPOLLIN;
        event.data.fd = clientsocket;
        int client_epoll = epoll_ctl(epoll_fd, EPOLL_CTL_ADD, clientsocket, &event);
        if(client_epoll == -1){
          cerr << "client not connected\n";
        } else{
          cout << "client connected\n";
        }
      } else{
        char buf[1024];
        ssize_t req = 5;
        const char *res = "+PONG\r\n";
        req = recv(fd, buf, sizeof(buf), 0);
        if(req == -1 || req == 0){
          close(fd);
        } else{
          send(fd, res, strlen(res), 0);
        }
        
      }
      
       
    }
  }
  
  
  close(sock);
  return 0;
}
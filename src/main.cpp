#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>

using namespace std;
int main(){
  cout << unitbuf;
  cerr << unitbuf;
  int sock = socket(AF_INET, SOCK_STREAM, 0);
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

  struct sockaddr_in client;
  socklen_t clientlen = sizeof(client);
  int clientsocket = accept(sock,(struct sockaddr*) &client, &clientlen);
  if(clientsocket == -1){
    cerr << "failed to accept the connection\n";
    close(sock);
    return -4;
  }
  cout << "client connected\n";
  const char *res = "+PONG\r\n";
  send(clientsocket, res, strlen(res), 0);
  close(clientsocket);
  close(sock);
  return 0;
}
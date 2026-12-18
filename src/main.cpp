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
#include <vector>
#include <string>
#include <deque>
#include <cstdint>
#include <iterator>
#include <unordered_map>
#include "parser.hpp"
#include "CommandHandler.hpp"


using namespace std;

std::vector<std::vector<std::string>> executeCommands(const std::vector<std::string>& command_array);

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
  if(sock_epoll == -1){
    cerr << "socket is not sent to kernal via epoll\n";
  }
  int MAX_EVENT = 1000;
  struct epoll_event events[MAX_EVENT];
  unordered_map<int, Parser> clients_map;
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
          Parser clientparser;
          clientparser.socket_fd = clientsocket;
          clientparser.current_state = STARTING;
          clientparser.read_buffer_ptr = 0;
          clients_map[clientsocket] = clientparser;
        }
      } else{
        char buffer[1024];
        ssize_t size_of_input = 5;
        string res = "-ERR unknown command\r\n";
        size_of_input = recv(fd, buffer, sizeof(buffer), 0);
        if(size_of_input == 0){
          epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr);
          close(fd);
          clients_map.erase(fd);
          continue;
        } else if(size_of_input == -1){
          if(errno == EAGAIN || errno == EWOULDBLOCK){
            continue;
          } else{
            epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr);
            close(fd);
            clients_map.erase(fd);
            continue;
          }
        } else{
          Parser& client = clients_map[fd];
          vector<uint8_t>& readbuff = client.read_buffer;
          readbuff.insert(readbuff.end(), buffer, buffer + size_of_input);
          int &p = client.read_buffer_ptr;
          vector<string>& command_array = client.command_array;
          ParseState& state = client.current_state;
          while(p < readbuff.size()){
            if(state == STARTING){
              if(readbuff[p] != '*'){
                state = STARTING;
                cerr << "invalid command, try again!!\n";
                readbuff.clear();
                command_array.clear();
                p = 0;
                break;
              }
              if(p+1 >= readbuff.size()){
                break;
              }
              p++;
              int parsenum = parseNumber(p, readbuff);
              if(parsenum == -1){
                p--;
                break;
              } else if(parsenum == -2){
                state = STARTING;
                cerr << "invalid command, try again!!\n";
                readbuff.clear();
                command_array.clear();
                p = 0;
                break;
              }
              p++;
              client.num_of_elements = parsenum;
              state = PARSING_ALL_ELEMENTS;
              
            } else if(state == PARSING_ALL_ELEMENTS){
              int prscmd = parseCommand(p, readbuff, command_array);
              if(prscmd == -1){
                break;
              } else if(prscmd == -2){
                cerr << "invalid command, try again!!\n";
                state = STARTING;
                command_array.clear();
                readbuff.clear();
                p = 0;
                break;
              }
              p++;
              client.num_of_elements--;
              if(client.num_of_elements == 0){
                // call CommandHandler here
                vector<vector<string>> output_cmd_array = executeCommands(command_array);
                string output = OutputString(output_cmd_array);
                if(!output.empty()){
                  send(fd, output.data(), output.size(), 0);
                }
                state = STARTING;
                command_array.clear();
                if(p >= readbuff.size()){
                  readbuff.clear();
                  p = 0;
                }
              }
            }
            
          }
        }
      }
    }
  }
  
  
  close(sock);
  return 0;
}

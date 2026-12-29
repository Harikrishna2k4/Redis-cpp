#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/epoll.h>
#include <vector>
#include <string>
#include <deque>
#include <cstdint>
#include <iterator>
#include <unordered_map>
#include <set>
#include <utility>
#include <chrono>
#include "parser.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <fcntl.h>
#include <variant>



using namespace std;
namespace fs = std::filesystem;
struct CommandContext {
  int client_fd;
  int numberOfBLPOP = 0;
  int execcommand = 0;
};

using CommandFn = std::function<std::vector<std::vector<std::string>>(const std::vector<std::string>&, CommandContext&)>;
extern std::unordered_map<std::string, std::variant<std::string, std::deque<std::string>, long long>> datahashmap;
extern std::unordered_map<std::string, long long> timerhashmap;
extern std::unordered_map<int, std::deque<std::vector<std::string>>> transactionQueueMap;
extern std::set<std::pair<long long, int>> expiringclientset;
extern std::unordered_map<int, std::deque<std::string>> clientToKeyMap;
extern std::unordered_map<std::string, std::deque<std::tuple<long long, long long, int>>> keyToClientMap;
extern const std::unordered_map<std::string, CommandFn> commandMap;
std::vector<std::vector<std::string>> executeCommands(const std::vector<std::string>& command_array, CommandContext& ctx);
void handleExec(const std::vector<std::string>& command_array, int fd, bool transactionAlreadyExist, CommandContext& cmdctx);
void handleDiscard(const std::vector<std::string>& command_array, int fd, bool transactionAlreadyExist);
void handleWatch(const std::vector<std::string>& command_array, int fd, bool transactionAlreadyExist);
extern std::string toLower(std::string s);
extern std::vector<std::string> split(std::string str, char delimiter);
std::string serializeToRESP(const std::vector<std::string>& command_array);
void closeEverything(int fd);
unordered_map<string, string> AOFmap = {
  {"dir", "."},
  {"appendonly", "no"},
  {"appenddirname", "appendonlydir"},
  {"appendfilename", "appendonly.aof"},
  {"appendfsync", "everysec"}
};
unordered_map<string, string> RDBmap = {
    {"dir", "."},
    {"dbfilename", "dump.rdb"}
  };
int aof_fd = -1;



int main(int argc, char* argv[]){
  AOFmap["dir"] = std::filesystem::current_path().string();
  RDBmap["dir"] = std::filesystem::current_path().string();
  for(int i = 0; i < argc; i++){
    string arg = argv[i];
    if(arg.starts_with("--")){
      string command = toLower(arg.substr(2, arg.size()));
      if(command == "dir"){
        if(argv[i+1] == nullptr) return 1;
        string value = argv[i+1];
        AOFmap["dir"] = fs::canonical(value).string();
        RDBmap["dir"] = fs::canonical(value).string();
        i++;
      } else if(AOFmap.contains(command)){
        if(argv[i+1] == nullptr) return 1;
        string value = argv[i+1];
        i++;
        if(command == "appenddirname" || command == "appendfilename"){
          AOFmap[command] = value;
        } else{
          AOFmap[command] = toLower(value);
        }
      } else if(RDBmap.contains(command)){
        if(argv[i+1] == nullptr) return 1;
        string value = argv[i+1];
        i++;
        if(command == "dbfilename"){
          RDBmap[command] = value;
        }
      } else{
        std::cerr << "Unrecognized option or bad number of args for: " << arg << "\n";
        return 1;
      }
    }
  }
  if(AOFmap["appendonly"] == "yes"){
    string directorypath = AOFmap["dir"] + "/" + AOFmap["appenddirname"];
    fs::create_directories(directorypath);
    string filepath = directorypath + "/" + AOFmap["appendfilename"];
    if(!fs::exists(filepath + ".manifest")){
      int aoffd = open((filepath + ".1.incr.aof").c_str(), O_RDWR | O_CREAT | O_APPEND, 0644);
      ofstream manifestfile(filepath + ".manifest", ios::app);
      aof_fd = aoffd;
      if (!manifestfile.is_open()){
        cerr << "Unable to open file";
        return 1;
    }
      manifestfile << "file " + AOFmap["appendfilename"] + ".1.incr.aof seq 1 type i\n";
      manifestfile << "file " + AOFmap["appendfilename"] + ".1.base.rdb seq 1 type b\n";
      manifestfile.close();
    } else{
      string linetext;
      ifstream manifestfile(filepath + ".manifest");
      if (!manifestfile){
        cerr << "Error opening manifest file";
        return 1;
      }
      while(getline(manifestfile, linetext)){
        vector<string> strlist = split(linetext, ' ');
        if(!linetext.empty() && strlist[strlist.size() - 1] == "b"){
          ifstream basefile(directorypath + "/" + strlist[1]);

          // read base file in RDB binary format

        } else if(!linetext.empty() && strlist[strlist.size() - 1] == "i"){
          int fd = open((directorypath + "/" + strlist[1]).c_str(), O_RDWR | O_CREAT | O_APPEND, 0644);
          if (fd == -1) {
              std::cerr << "Error opening the  append only file!";
              return 1;
          }
          aof_fd = fd;
          std::vector<uint8_t> readbuff;
          uint8_t buffer[4096];
          ssize_t readsize;
          while((readsize = read(fd, buffer, sizeof(buffer))) > 0){
            readbuff.insert(readbuff.end(), buffer, buffer + readsize);
          }
          int p = 0;
          vector<string> command_array;
          Parser clientaof;
          ParseState state;
          state = STARTING;
          vector<vector<string>> transactionlist;
          bool multiflag = true;
          while(p < readbuff.size()){
            if(state == STARTING){
              if(p+1 >= readbuff.size()) break;
                p++;
                int parsenum = parseNumber(p, readbuff);
                p++;
                clientaof.num_of_elements = parsenum;
                state = PARSING_ALL_ELEMENTS;
            } else if(state == PARSING_ALL_ELEMENTS){
              int prscmd = parseCommand(p, readbuff, command_array);
              p++;
              clientaof.num_of_elements--;
            }
            if(clientaof.num_of_elements == 0){
              CommandContext cmdctx;
              cmdctx.client_fd = -1;
              if(toLower(command_array[0]) == "multi"){
                multiflag = false;
              } else if(multiflag){
                executeCommands(command_array, cmdctx);
              } else if(toLower(command_array[0]) == "exec"){
                for(int i = 0; i < transactionlist.size(); i++){
                  executeCommands(transactionlist[i], cmdctx);
                }
                transactionlist.clear();
                multiflag = true;
              } else{
                transactionlist.push_back(command_array);
              }
              state = STARTING;
              command_array.clear();
            }
          }
        }
      }
    }
  } else{
    string rdbpath = RDBmap["dir"] + "/" + RDBmap["dbfilename"];
    if(fs::exists(rdbpath)){
      int rdb_fd = open((rdbpath).c_str(), O_RDWR | O_CREAT | O_APPEND, 0644);
      std::vector<uint8_t> readbuff;
      uint8_t buffer[4096];
      ssize_t readsize;
      while((readsize = read(rdb_fd, buffer, sizeof(buffer))) > 0){
        readbuff.insert(readbuff.end(), buffer, buffer + readsize);
      }
      string redisfileflag(readbuff.begin(), readbuff.begin() + 5);
      if(redisfileflag != "REDIS"){
        cerr << "Invalid RDB file";
        return 1;
      }
      size_t p = 0;
       while(p < readbuff.size() && readbuff[p] != 254 && readbuff[p] != 255){ // FE
        p++;
       }
       if (p >= readbuff.size() || readbuff[p] == 255) return 1;
       p++;
       // handle database index
       while(p < readbuff.size() && readbuff[p] != 251){ // FB
        p++;
       }
       p++;
       int hashmapSize = readRDBsize(readbuff, p);
       int noOfExiryKeys = readRDBsize(readbuff, p);
       for(int numofkeys = 0; numofkeys < hashmapSize; numofkeys++){
        if(p >readbuff.size()) return 1;
        if(readbuff[p] == 252 || readbuff[p] == 253){
          int num = 4;
          if(readbuff[p] == 252) num = 8;
          p++;
          long long millisecExpiry = 0;
          for(int i = 0; i < num; i++){
            millisecExpiry |= static_cast<uint64_t> (readbuff[p]) << (i * 8);
            p++;
          }
          if(num == 4) millisecExpiry *= 1000;
          timerhashmap[parseRDB(readbuff, p)] = millisecExpiry;
        } else{
          parseRDB(readbuff, p);
        }
       }
    }
  }


  cout << unitbuf;
  cerr << unitbuf;
  int sock = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
  if(sock == -1){
    cerr << "cannot create a socket\n";
    if (aof_fd != -1) {
        fsync(aof_fd); 
        close(aof_fd);
    }
    return -1;
  }

  int reuse = 1;
  if(setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0){
    cerr << "setsockopt failed\n";
    if (aof_fd != -1) {
        fsync(aof_fd); 
        close(aof_fd);
    }
    return 1;
  }

  struct sockaddr_in hint;
  hint.sin_family = AF_INET;
  hint.sin_port = htons(6379);
  hint.sin_addr.s_addr = htonl(INADDR_ANY);

  if(bind(sock, (struct sockaddr*) &hint, sizeof(hint)) == -1){
    cerr << "cannot bind to socket\n";
    if (aof_fd != -1) {
        fsync(aof_fd); 
        close(aof_fd);
    }
    return -2;
  }

  int connectionbacklog = 5;
  if(listen(sock, connectionbacklog) == -1){
    cerr << "failer to listen\n";
    if (aof_fd != -1) {
        fsync(aof_fd); 
        close(aof_fd);
    }
    return -3;
  }
  int epoll_fd = epoll_create1(0);
  if(epoll_fd == -1){
    cerr << "error in creating epoll\n";
    if (aof_fd != -1) {
        fsync(aof_fd); 
        close(aof_fd);
    }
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

  long long aofEverySecCounter = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  while(true){
    long long timeout = -1;
    if(!expiringclientset.empty()){
      auto [expirytime, fd] = *expiringclientset.begin();
      long long nowmillisec = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
      timeout = expirytime - nowmillisec;
      if(timeout < 0) timeout = 0;
    }
    if((timeout == -1 || timeout > 1000) && AOFmap["appendfsync"] == "everysec" && aof_fd != -1){
      timeout = 1000;
    }
    int no_of_events = epoll_wait(epoll_fd, events, MAX_EVENT, timeout);
    long long nowmillisec = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if(AOFmap["appendfsync"] == "everysec"){
      if(nowmillisec - aofEverySecCounter >= 1000){
        if(aof_fd != -1){
          aofEverySecCounter = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
          fsync(aof_fd);
        }
      }
    }
    while(!expiringclientset.empty() && expiringclientset.begin()->first <= nowmillisec){
      auto [expirytime, fd] = *expiringclientset.begin();
      expiringclientset.erase(expiringclientset.begin());
      std::deque<std::string> keylist = clientToKeyMap[fd];
      for(int i = 0; i < keylist.size(); i++){
          std::string removekey = keylist[i];
          std::erase_if(keyToClientMap[removekey], [fd](const auto& element){ return std::get<2>(element) == fd;});
          if(keyToClientMap[removekey].empty()) keyToClientMap.erase(removekey);
      }            
      clientToKeyMap.erase(fd);
      string temp = "*-1\r\n";
      send(fd, temp.data(), temp.size(), 0);
    }
    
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
        if(size_of_input == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && size_of_input == -1)){
          closeEverything(fd);
        }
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
            if(clientToKeyMap.contains(fd)) break;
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
            }
            if(client.num_of_elements == 0){
              // call CommandHandler here
              CommandContext cmdctx;
              cmdctx.client_fd = fd;
              std::string cmd = command_array[0];
              std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::toupper);
              bool transactionAlreadyExist = transactionQueueMap.contains(fd);
              vector<vector<string>> output_cmd_array = {};
                if(cmd == "EXEC"){
                  handleExec(command_array, fd, transactionAlreadyExist, cmdctx);
                } else if(cmd == "WATCH"){
                  handleWatch(command_array, fd, transactionAlreadyExist);
                } else if(cmd == "DISCARD"){
                  handleDiscard(command_array, fd, transactionAlreadyExist);
                } else if(transactionAlreadyExist && cmd != "MULTI"){
                  std::deque<std::vector<std::string>>& queue = transactionQueueMap[fd];
                  queue.push_back(command_array);
                  output_cmd_array = {{"QUEUED"}, {"SIMPLE"}};
                  string output = OutputString(output_cmd_array);
                  send(fd, output.data(), output.size(), 0);
                }  else{
                  output_cmd_array = executeCommands(command_array, cmdctx);
                  string output = OutputString(output_cmd_array);
                  if(!output.empty()){
                    send(fd, output.data(), output.size(), 0);
                  }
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
  
  if (aof_fd != -1) {
      fsync(aof_fd); 
      close(aof_fd);
  }
  close(sock);
  return 0;
}

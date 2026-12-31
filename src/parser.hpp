#pragma once
#include <vector>
#include <string>
#include <deque>
#include <cstdint>
#include <variant>


extern std::unordered_map<std::string, std::variant<std::string, std::deque<std::string>, long long>> datahashmap;

enum ParseState{
  STARTING,
  PARSING_ALL_ELEMENTS,
  PARSING_ELEMENT_LETTERS
};


struct Parser{
  int socket_fd = -1;
  std::vector<uint8_t> read_buffer;
  int read_buffer_ptr = 0;
  ParseState current_state = STARTING;
  int num_of_elements = 0;
  int num_of_letters = 0;
  std::vector<std::string> command_array;
  std::deque<uint8_t> write_buffer;
};


inline int parseNumber(int& p, std::vector<uint8_t>& readbuff){
  if(p >= readbuff.size() || '0' > readbuff[p] || readbuff[p] > '9'){
    return -2;
  }
  int x = p;
  int num = 0;
  while(p < readbuff.size()){
    if(('0' <= readbuff[p] && readbuff[p] <= '9') && p == readbuff.size() - 1){
      p = x;
      return -1;
    } else if(readbuff[p] == '\r' && p == readbuff.size() - 1){
      p = x;
      return -1;
    } else if(p + 1 < readbuff.size() && readbuff[p] == '\r' && readbuff[p+1] == '\n'){
      p++;
      return num;
    } else if('0' <= readbuff[p] && readbuff[p] <= '9'){
      num = num * 10 + (readbuff[p] - '0');
    } else{
      p = x;
      return -2;
    }
    p++;
  }
  return -1;
}



inline int parseCommand(int& p, std::vector<uint8_t>& readbuff, std::vector<std::string>& command_array){
  int x = p;
  if(readbuff[p] != '$'){
    return -2;
  }
  if(p+1 >= readbuff.size()){
    p = x;
    return -1;
  }
  p++;
  int num_of_letters = parseNumber(p, readbuff);
  if(num_of_letters < 0){
    p = x;
    return num_of_letters;
  }
  p++;
  if(p + num_of_letters + 1 >= readbuff.size()){
    p = x;
    return -1;
  }
  std::string command(readbuff.begin() + p, readbuff.begin() + p + num_of_letters);
  command_array.push_back(command);
  p += num_of_letters + 1;
  return 0;
}


inline std::string OutputString(std::vector<std::vector<std::string>>& output_cmd_array){
  std::string output;
  if(output_cmd_array[0].size() == 1 && output_cmd_array[1][0] == "ERROR"){
    output = "-ERR " + output_cmd_array[0][0] + "\r\n";
    return output;
  } else if(output_cmd_array[0].size() == 1 && output_cmd_array[1][0] == "SIMPLE"){
    output = "+" + output_cmd_array[0][0] + "\r\n";
    return output;
  } else if(output_cmd_array[0].size() == 1 && output_cmd_array[1][0] == "BULK"){
    output = "$" + std::to_string(output_cmd_array[0][0].size()) + "\r\n" + output_cmd_array[0][0] + "\r\n";
    return output;
  } else if(output_cmd_array[1][0] == "NULL"){
    return "$-1\r\n";
  } else if(output_cmd_array[0].size() == 1 && output_cmd_array[1][0] == "INTEGER"){
    return ":"+ output_cmd_array[0][0] +"\r\n";
  } else if (output_cmd_array[0].size() == 1 && output_cmd_array[1][0] == "WRONGTYPE") {
    return "-WRONGTYPE " + output_cmd_array[0][0] + "\r\n";
  } else if(output_cmd_array[1][0] == "ARRAY"){
    std::string outputstr = "*" + std::to_string(output_cmd_array[0].size()) + "\r\n";
    for(int i = 0; i < output_cmd_array[0].size(); i++){
      outputstr +="$" + std::to_string(output_cmd_array[0][i].size()) + "\r\n" + output_cmd_array[0][i] + "\r\n";
    }
    return outputstr;
  } else if(output_cmd_array[1][0] == "NULLARRAY"){
    return "*-1\r\n";
  } else if(output_cmd_array[1][0] == "BLOCK"){
    return "";
  }
  return "";
}

inline std::vector<uint8_t> writeRDBsize(size_t size){
  uint8_t temp = 0;
  std::vector<uint8_t> ans;
  if(size <= 63){
    return {static_cast<uint8_t>(size)};
  }
  if(size <= 16383){
    temp = (1 << 6);
    uint16_t shrinkedsize = static_cast<uint16_t>(size);
    for(int i = 13; i >= 8; i--){
      uint16_t digitextracter = 1;
      digitextracter <<= i;
      digitextracter &= shrinkedsize;
      temp |= (digitextracter >> 8);
    }
    ans.push_back(temp);
    temp = 0;
    for(int i = 7; i >= 0; i--){
      uint32_t digitextracter = 1;
      digitextracter <<= i;
      digitextracter &= shrinkedsize;
      temp |= digitextracter;
    }
    ans.push_back(temp);
    return ans;
  }
  ans.push_back((1 << 7));
  uint32_t shrinkedsize = static_cast<uint32_t>(size);
  int i = 31;
  while(i >= 0){
    temp = 0;
    for(int j = 0; j < 8; j++){
      uint32_t digitextracter = 1;
      digitextracter <<= i;
      digitextracter &= shrinkedsize;
      temp |= (digitextracter >> ((i / 8) * 8));
      i--;
    }
    ans.push_back(temp);
  }
  return ans;
}


inline std::vector<uint8_t> writeRDBstring(std::string str){
  std::vector<uint8_t> ans;
  std::vector<uint8_t> encoded_size = writeRDBsize(str.size());
  ans.insert(ans.end(), encoded_size.begin(), encoded_size.end());

  
}



inline int readRDBsize(const std::vector<uint8_t>& readbuff, size_t& p){
  uint8_t len = readbuff[p];
  int size = 0;
  if((((len >> 7) & 1) == 0) && (((len >> 6) & 1) == 0)){// length till 63
    size = len & 0x3F;
    p++;
  } else if((((len >> 7) & 1) == 1) && (((len >> 6) & 1) == 0)){// very large number
    p++;
    size = (static_cast<uint32_t>(readbuff[p]) << 24) | (static_cast<uint32_t>(readbuff[p+1]) << 16) | (static_cast<uint32_t>(readbuff[p+2]) << 8) | static_cast<uint32_t>(readbuff[p+3]);
    p += 4;
  } else if((((len >> 7) & 1) == 0) && (((len >> 6) & 1) == 1)){// medium size number
    size = (static_cast<uint16_t>(readbuff[p] & 0x3F) << 8) | readbuff[p+1];
    p += 2;
  }
  return size;
}


inline std::string readRDBstring(const std::vector<uint8_t>& readbuff, size_t& p){
  uint8_t len = readbuff[p];
  std::string str;
  int size = readRDBsize(readbuff, p);
  if((((len >> 7) & 1) == 1) && (((len >> 6) & 1) == 1)){// number as string
    if(len == 0xC0){
      p++;
      str = std::to_string(static_cast<int8_t>(readbuff[p]));
      size = 1;
    } else if(len == 0xC1){
      p++;
      str = std::to_string(static_cast<int16_t>((static_cast<int16_t>(readbuff[p+1]) << 8) | readbuff[p]));
      size = 2;
    } else if(len == 0xC2){
      p++;
      str = std::to_string(static_cast<int32_t>((static_cast<uint32_t>(readbuff[p+3]) << 24) | (static_cast<uint32_t>(readbuff[p+2]) << 16) | (static_cast<uint32_t>(readbuff[p+1]) << 8) | static_cast<uint32_t>(readbuff[p])));
      size = 4;
    }
  } else{
    str.assign(reinterpret_cast<const char*>(&readbuff[p]), size);
  }
  
  p += size;
  return str;
}


inline std::string parseRDB(const std::vector<uint8_t>& readbuff, size_t& p){
  uint8_t valuetype = readbuff[p];
  p++;
  std::string key = readRDBstring(readbuff, p);
  if(valuetype == 0){ //string
    std::string value = readRDBstring(readbuff, p);
    datahashmap[key] = value;
  } else if(valuetype == 1){ //list
    int listsize = readRDBsize(readbuff, p);
    std::deque<std::string> list;
    for(int i = 0; i < listsize; i++){
      list.push_back(readRDBstring(readbuff, p));
    }
    datahashmap[key] = list;
  }
  return key;
}


inline bool handleBinaryFile(int fd){
  std::vector<uint8_t> readbuff;
  uint8_t buffer[4096];
  ssize_t readsize;
  while((readsize = read(fd, buffer, sizeof(buffer))) > 0){
    readbuff.insert(readbuff.end(), buffer, buffer + readsize);
  }
  if (readbuff.empty()){
    close(fd);
    return true;
  }
  std::string redisfileflag(readbuff.begin(), readbuff.begin() + 5);
  if (readbuff.size() < 5 || std::string(readbuff.begin(), readbuff.begin() + 5) != "REDIS"){
    close(fd);
    return false;
  };
  size_t p = 0;
  while(p < readbuff.size() && readbuff[p] != 254 && readbuff[p] != 255){ // FE
    p++;
  }
  if (p >= readbuff.size() || readbuff[p] == 255){
    close(fd);
    return false;
  }
  p++;
  // handle database index
  while(p < readbuff.size() && readbuff[p] != 251){ // FB
    p++;
  }
  p++;
  int hashmapSize = readRDBsize(readbuff, p);
  int noOfExiryKeys = readRDBsize(readbuff, p);
  for(int numofkeys = 0; numofkeys < hashmapSize; numofkeys++){
    if(p >= readbuff.size()){
      close(fd);
      return false;
    }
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
  close(fd);
  return true;
}


inline void readAOFfile(int fd){
  std::vector<uint8_t> readbuff;
  uint8_t buffer[4096];
  ssize_t readsize;
  while((readsize = read(fd, buffer, sizeof(buffer))) > 0){
    readbuff.insert(readbuff.end(), buffer, buffer + readsize);
  }
  int p = 0;
  std::vector<std::string> command_array;
  Parser clientaof;
  ParseState state;
  state = STARTING;
  std::vector<std::vector<std::string>> transactionlist;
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
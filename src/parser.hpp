#pragma once
#include <vector>
#include <string>
#include <deque>
#include <cstdint>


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
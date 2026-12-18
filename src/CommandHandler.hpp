#include <string>
#include <vector>
#include <unordered_map>
#include <functional>
#include <algorithm>
#include <chrono>
#include <tuple>
#include <cctype>

std::string toUpper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::toupper(c); });
    return s;
}


using CommandFn = std::function<std::vector<std::vector<std::string>>(const std::vector<std::string>&)>;

std::unordered_map<std::string, std::string> datahashmap;

std::unordered_map<std::string, std::tuple<long long, std::chrono::time_point<std::chrono::steady_clock>, std::string>> timerhashmap;

static std::vector<std::vector<std::string>> handlePing(const std::vector<std::string>& command_array){
    if(command_array.size() > 2){
        return {{"Wrong number of arguements!"},{"ERROR"}};
    }
    if (command_array.size() == 2){
        return {{command_array[1]},{"BULK"}};
    }
    return {{"PONG"},{"SIMPLE"}};
}

static std::vector<std::vector<std::string>> handleEcho(const std::vector<std::string>& command_array){
    if(command_array.size() == 1 || command_array.size() > 2){
        return {{"Wrong number of arguements!"},{"ERROR"}};
    }
    return {{command_array[1]},{"BULK"}};
}

static std::vector<std::vector<std::string>> handleSet(const std::vector<std::string>& command_array){
    
    int size = command_array.size();
    if(size < 3){
        return {{"Wrong number of arguements!"},{"ERROR"}};
    } else if(size == 3){
        datahashmap[command_array[1]] = command_array[2];
        timerhashmap.erase(command_array[1]);
        return {{"OK"},{"SIMPLE"}};
    } else if(size == 5){
        std::string timetype = toUpper(command_array[3]);
        if(timetype == "EX" || timetype == "PX"){
            if(timerhashmap.contains(command_array[1])){
                timerhashmap.erase(command_array[1]);
                datahashmap.erase(command_array[1]);
            }
            timerhashmap[command_array[1]] = {std::stoi(command_array[4]), std::chrono::steady_clock::now(), command_array[3]};
            datahashmap[command_array[1]] = command_array[2];
            return {{"OK"},{"SIMPLE"}};
        } else{
            return {{"Wrong arguement"},{"ERROR"}};
        }
    }
    return {};
}

static std::vector<std::vector<std::string>> handleGet(const std::vector<std::string>& command_array){
    std::chrono::time_point<std::chrono::steady_clock> nowtime = std::chrono::steady_clock::now();
    if(command_array.size() != 2){
        return {{"Wrong number of arguements!"},{"ERROR"}};
    } else if(!datahashmap.contains(command_array[1])){
        return {{"-1"}, {"NULL"}};
    } else if(timerhashmap.contains(command_array[1])){
        auto [expiryduration, starttime, timetype] = timerhashmap[command_array[1]];
        std::string timeunit = toUpper(timetype);
        auto elapsedduration = nowtime - starttime;
        auto elapsedmillisec = std::chrono::duration_cast<std::chrono::milliseconds>(elapsedduration).count();
        auto elapsedsec = std::chrono::duration_cast<std::chrono::seconds>(elapsedduration).count();
        if(timeunit == "PX" && elapsedmillisec < expiryduration){
            return {{datahashmap.at(command_array[1])}, {"BULK"}};
        } else if(timeunit == "EX" && elapsedsec < expiryduration){
            return {{datahashmap.at(command_array[1])}, {"BULK"}};
        } else{
            return {{"-1"}, {"NULL"}};
        }
    }
    return {{datahashmap.at(command_array[1])}, {"BULK"}};
}

static const std::unordered_map<std::string, CommandFn> commandMap = {
    {"ECHO", handleEcho},
    {"PING", handlePing},
    {"SET", handleSet},
    {"GET", handleGet}
};

inline std::vector<std::vector<std::string>> executeCommands(const std::vector<std::string>& command_array){
    if(command_array.empty()){
        return {};
    }
    std::string cmd = command_array[0];
    std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::toupper);
    auto it = commandMap.find(cmd);
    if(it != commandMap.end()){
        return it -> second(command_array);
    }
    return {{"Unknown command"},{"ERROR"}};
}



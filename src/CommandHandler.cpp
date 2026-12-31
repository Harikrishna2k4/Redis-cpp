#include <string>
#include <vector>
#include <unordered_map>
#include <functional>
#include <algorithm>
#include <chrono>
#include <tuple>
#include <variant>
#include <cctype>
#include <deque>
#include <set>
#include <utility>
#include <sys/socket.h>
#include <unordered_set>
#include <charconv>
#include "parser.hpp"
#include <climits>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <bits/stdc++.h>
#include <functional>
#include <fcntl.h>


struct CommandContext {
    int client_fd;
    int numberOfBLPOP = 0;
    int execcommand = 0;
};


using CommandFn = std::function<std::vector<std::vector<std::string>>(const std::vector<std::string>&, CommandContext&)>;

std::unordered_map<std::string, std::variant<std::string, std::deque<std::string>, long long>> datahashmap;
std::unordered_map<int, std::deque<std::string>> clientToKeyMap;
std::unordered_map<std::string, std::deque<std::tuple<long long, long long, int>>> keyToClientMap; // tuple(timecreated, lifetimeduration, fd)
std::unordered_map<std::string, long long> timerhashmap; // <key, unix time in millisecond>
std::set<std::pair<long long, int>> expiringclientset;
std::unordered_map<int, std::deque<std::vector<std::string>>> transactionQueueMap;
std::unordered_map<int, std::deque<std::string>> clientToKeyWatchMap;
std::unordered_map<std::string, std::deque<int>> keyToClientWatchMap;
std::unordered_map<int, bool> clientToBoolWatchMap;
extern std::unordered_map<std::string, std::string> AOFmap;
extern std::unordered_map<std::string, std::string> RDBmap;
extern int aof_fd;

std::string toUpper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::toupper(c); });
    return s;
}
std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

std::string serializeToRESP(const std::vector<std::string>& command_array){
    std::string resp;
    resp = "*" + std::to_string(command_array.size()) + "\r\n";
    for(int i = 0; i < command_array.size(); i++){
        resp += "$" + std::to_string(command_array[i].size()) + "\r\n" + command_array[i] + "\r\n";
    }
    return resp;
}

std::vector<std::string> split(std::string str, char delimiter){
    std::stringstream ss(str);
    std::vector<std::string> res;
    std::string token;
    while (getline(ss, token, delimiter)) {
        res.push_back(token);
    }
    return res;
}

void addTowatchHashmaps(const std::string& key){
    if(keyToClientWatchMap.contains(key)){
        std::deque<int> watchingClientslist = keyToClientWatchMap[key];
        for(int i = 0; i < watchingClientslist.size(); i++){
            clientToBoolWatchMap[watchingClientslist[i]] = true;
        }
    }
}

inline bool commandValidtime(const std::string& key, int fd){
    if(timerhashmap.contains(key)){
        long long now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        long long expirytime = timerhashmap[key];
        if(now_ms >= expirytime){
            datahashmap.erase(key);
            timerhashmap.erase(key);
            addTowatchHashmaps(key);
            return false;
        }
    }
    return true;
}

static std::vector<std::vector<std::string>> handlePing(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() > 2){
        return {{"Wrong number of arguements!"},{"ERROR"}};
    }
    if (command_array.size() == 2){
        return {{command_array[1]},{"BULK"}};
    }
    return {{"PONG"},{"SIMPLE"}};
}


static std::vector<std::vector<std::string>> handleEcho(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() == 1 || command_array.size() > 2){
        return {{"Wrong number of arguements!"},{"ERROR"}};
    }
    return {{command_array[1]},{"BULK"}};
}


static std::vector<std::vector<std::string>> handleSet(const std::vector<std::string>& command_array, CommandContext& ctx){
    int size = command_array.size();
    if(size < 3){
        return {{"Wrong number of arguements!"},{"ERROR"}};
    }
    std::string key = command_array[1];
    if(size == 3){
        datahashmap[key] = command_array[2];
        timerhashmap.erase(key);
        addTowatchHashmaps(key);
        return {{"OK"},{"SIMPLE"}};
    } else if(size == 5){
        std::string timer = command_array[4];
        std::string timetype = toUpper(command_array[3]);
        if(timetype == "EX" || timetype == "PX"){
            if(timerhashmap.contains(key)){
                timerhashmap.erase(key);
                datahashmap.erase(key);
            }
            long long num = 0;
            const char* start = timer.data();
            const char* end = start + timer.size();
            auto [ptr, ec] = std::from_chars(start, end, num);
            if (ec != std::errc() || ptr != end) {
                return {{"Value is not an integer or out of range"}, {"ERROR"}};
            }
            long long now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            long long expireAt = 0;
            if (timetype == "EX") {
                expireAt = now_ms + (num * 1000);
            } else if(timetype == "PX"){
                expireAt = now_ms + num;
            } else{
                expireAt = num;
            }
            if(expireAt >= now_ms){
                timerhashmap.erase(key);
                datahashmap.erase(key);
                addTowatchHashmaps(key);
                return {{"OK"}, {"SIMPLE"}};
            }
            datahashmap[key] = command_array[2];
            addTowatchHashmaps(key);
            return {{"OK"},{"SIMPLE"}};
        } else{
            return {{"Wrong arguement"},{"ERROR"}};
        }
    }
    return {{"WRONG arguements"}, {"ERROR"}};
}


static std::vector<std::vector<std::string>> handleGet(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() != 2){
        return {{"Wrong number of arguements!"},{"ERROR"}};
    } else if(!datahashmap.contains(command_array[1])){
        return {{"-1"}, {"NULL"}};
    }
    if(!commandValidtime(command_array[1], ctx.client_fd)){
        return {{"-1"}, {"NULL"}};
    }
    if(auto* str = std::get_if<std::string>(& datahashmap.at(command_array[1]))){
        return {{*str}, {"BULK"}};
    }
    return {{"Operation against a key holding the wrong kind of value"}, {"WRONGTYPE"}};
}


static std::vector<std::vector<std::string>> handleRpush(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() < 3){
        return {{"Minimum three arguements required!"},{"ERROR"}};
    }
    std::string key = command_array[1];
    commandValidtime(key, ctx.client_fd);
    if(!datahashmap.contains(key)){
        std::deque<std::string> temp;
        datahashmap[key] = temp;
    }
    auto* liststr_ptr = std::get_if<std::deque<std::string>>(& datahashmap.at(key));
    if(liststr_ptr == nullptr) return {{"Operation against a key holding the wrong kind of value"}, {"WRONGTYPE"}};
    for(int i = 2; i < command_array.size(); i++){
        liststr_ptr -> push_back(command_array[i]);
    }
    std::string sizestring = std::to_string(liststr_ptr -> size());
    if(keyToClientMap.contains(key)){
        std::deque<std::tuple<long long, long long, int>>& queue = keyToClientMap[key];
        while(!queue.empty() && !liststr_ptr -> empty()){
            auto [timecreated, lifetimeduration, fd] = queue.front();
            queue.pop_front();
            if(lifetimeduration > 0) expiringclientset.erase({timecreated + lifetimeduration, fd});
            std::deque<std::string> keylist = clientToKeyMap[fd];
            for(int i = 0; i < keylist.size(); i++){
                std::string removekey = keylist[i];
                if (removekey == key) continue;
                std::erase_if(keyToClientMap[removekey], [fd](const auto& element){ return std::get<2>(element) == fd;});
                if(keyToClientMap[removekey].empty()) keyToClientMap.erase(removekey);
            }            
            clientToKeyMap.erase(fd);
            long long nowmillisec = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            if(lifetimeduration == 0 || timecreated + lifetimeduration > nowmillisec){
                std::string deletedelement = liststr_ptr -> front();
                liststr_ptr -> pop_front();
                ctx.numberOfBLPOP++;
                std::string output = "*2\r\n$" + std::to_string(key.size()) + "\r\n" + key + "\r\n$" + std::to_string(deletedelement.size()) + "\r\n" + deletedelement + "\r\n";
                if(!output.empty()){
                  send(fd, output.data(), output.size(), 0);
                }
            }
        }
        if(queue.empty()) keyToClientMap.erase(key);
        if(liststr_ptr -> empty()) datahashmap.erase(key);
    }
    addTowatchHashmaps(command_array[1]);
    return {{sizestring},{"INTEGER"}};
}


static std::vector<std::vector<std::string>> handleLpush(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() < 3){
        return {{"Minimum three arguements required!"},{"ERROR"}};
    }
    std::string key = command_array[1];
    commandValidtime(command_array[1], ctx.client_fd);
    if(!datahashmap.contains(command_array[1])){
        std::deque<std::string> temp;
        datahashmap[command_array[1]] = temp;
    } 
    auto* liststr_ptr = std::get_if<std::deque<std::string>>(& datahashmap.at(command_array[1]));
    if(liststr_ptr == nullptr) return {{"Operation against a key holding the wrong kind of value"}, {"WRONGTYPE"}};
    for(int i = 2; i < command_array.size(); i++){
        liststr_ptr -> push_front(command_array[i]);
    }
    std::string sizestring = std::to_string(liststr_ptr -> size());
    if(keyToClientMap.contains(key)){
        std::deque<std::tuple<long long, long long, int>>& queue = keyToClientMap[key];
        while(!queue.empty() && !liststr_ptr -> empty()){
            auto [timecreated, lifetimeduration, fd] = queue.front();
            queue.pop_front();
            if(lifetimeduration > 0) expiringclientset.erase({timecreated + lifetimeduration, fd});
            std::deque<std::string> keylist = clientToKeyMap[fd];
            for(int i = 0; i < keylist.size(); i++){
                std::string removekey = keylist[i];
                if (removekey == key) continue;
                std::erase_if(keyToClientMap[removekey], [fd](const auto& element){ return std::get<2>(element) == fd;});
                if(keyToClientMap[removekey].empty()) keyToClientMap.erase(removekey);
            }            
            clientToKeyMap.erase(fd);
            long long nowmillisec = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            if(lifetimeduration == 0 || timecreated + lifetimeduration > nowmillisec){
                std::string deletedelement = liststr_ptr -> front();
                liststr_ptr -> pop_front();
                ctx.numberOfBLPOP++;
                std::string output = "*2\r\n$" + std::to_string(key.size()) + "\r\n" + key + "\r\n$" + std::to_string(deletedelement.size()) + "\r\n" + deletedelement + "\r\n";
                if(!output.empty()){
                  send(fd, output.data(), output.size(), 0);
                }
            }
        }
        if(queue.empty()) keyToClientMap.erase(key);
        if(liststr_ptr -> empty()) datahashmap.erase(key);
    }
    addTowatchHashmaps(command_array[1]);
    return {{sizestring },{"INTEGER"}};
}


static std::vector<std::vector<std::string>> handleLrange(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() != 4) return {{"Exactly four arguements required!"},{"ERROR"}};
    bool startnegative = false;
    bool endnegative = false;
    if(command_array[2][0] == '-') startnegative = true;
    if(command_array[3][0] == '-') endnegative = true;
    for(int j = 2; j <= 3; j++){
        std::string str = command_array[j];
        if (str.empty()) return {{"Wrong arguement"}, {"ERROR"}};
        for(int i = 0; i < str.size(); i++){
            if(j==2 && startnegative && i==0){
                if(command_array[2].size() == 1) return {{"WRONG arguements"}, {"ERROR"}};
                continue;
            }
            if(j==3 && endnegative && i==0){
                if(command_array[3].size() == 1) return {{"WRONG arguements"}, {"ERROR"}};
                continue;
            }
            if('0'> str[i] || str[i] > '9') return {{"Wrong arguement"},{"ERROR"}};
        }
    }
    if(!commandValidtime(command_array[1], ctx.client_fd) || !datahashmap.contains(command_array[1])){
        return {{},{"ARRAY"}};
    }
    auto* liststr_ptr = std::get_if<std::deque<std::string>>(& datahashmap.at(command_array[1]));
    if(liststr_ptr == nullptr) return {{"Operation against a key holding the wrong kind of value"}, {"WRONGTYPE"}};
    long long size = static_cast<long long>(liststr_ptr -> size());
    int start = stoi(command_array[2]);
    int end = stoi(command_array[3]);
    if(startnegative && start + size < 0){
        start = 0;
    } else if(startnegative){
        start = size + start;
    }
    if(end + size < 0) return {{},{"ARRAY"}};
    if(endnegative){
        end = size + end;
    } else if(end >= size){
        end = size - 1;
    }
    if(start >= size || start > end) return {{},{"ARRAY"}};
    std::vector<std::string> output_cmd_array;
    for(int i = start; i <= end; i++){
        output_cmd_array.push_back((*liststr_ptr)[i]);
    }
    return {output_cmd_array,{"ARRAY"}};
}


static std::vector<std::vector<std::string>> handleLlen(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() != 2){
        return {{"Exactly two arguements required!"},{"ERROR"}};
    }
    if(!commandValidtime(command_array[1], ctx.client_fd) || !datahashmap.contains(command_array[1])){
        return {{"0"}, {"INTEGER"}};
    }
    auto* liststr_ptr = std::get_if<std::deque<std::string>>(& datahashmap.at(command_array[1]));
    if(liststr_ptr == nullptr) return {{"Operation against a key holding the wrong kind of value"}, {"WRONGTYPE"}};
    return {{std::to_string(liststr_ptr -> size())}, {"INTEGER"}};
}


static std::vector<std::vector<std::string>> handleLpop(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() < 2 || command_array.size() > 3){
        return {{"Minimum two arguements required!"},{"ERROR"}};
    }
    if(!commandValidtime(command_array[1], ctx.client_fd) || !datahashmap.contains(command_array[1])){
        return {{}, {"NULL"}};
    }
    auto* liststr_ptr = std::get_if<std::deque<std::string>>(& datahashmap.at(command_array[1]));
    if(liststr_ptr == nullptr) return {{"Operation against a key holding the wrong kind of value"}, {"WRONGTYPE"}};
    long long size = static_cast<long long>(liststr_ptr -> size());
    if(size == 0) return {{}, {"NULL"}};
    if(command_array.size() == 3){
        std::string str = command_array[2];
        for(int i = 0; i < str.size(); i++){
            if('0'> str[i] || str[i] > '9') return {{"Wrong arguement"},{"ERROR"}};
        }
        std::vector<std::string> output_cmd_array;
        long long count = stoll(command_array[2]);
        if(count > size) count = size;
        for(int i = 0; i < count; i++){
            output_cmd_array.push_back(liststr_ptr -> front());
            liststr_ptr -> pop_front();
        }
        if(liststr_ptr -> size() == 0){
            datahashmap.erase(command_array[1]);
            timerhashmap.erase(command_array[1]);
        }
        addTowatchHashmaps(command_array[1]);
        return {output_cmd_array, {"ARRAY"}};
    } else{
        std::string frontelement = liststr_ptr -> front();
        liststr_ptr->pop_front();
        if(liststr_ptr -> size() == 0){
            datahashmap.erase(command_array[1]);
            timerhashmap.erase(command_array[1]);
        }
        addTowatchHashmaps(command_array[1]);
        return {{frontelement}, {"BULK"}};
    }
}


static std::vector<std::vector<std::string>> handleBlpop(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() < 3){
        return {{"Minimum three arguements required!"},{"ERROR"}};
    }
    std::string str = command_array[command_array.size() - 1];
    if (str == ".") return {{"Wrong arguement"}, {"ERROR"}};
    int decimalpointcount = 0;
    std::unordered_set<std::string> visitedkeys;
    for(int i = 0; i < str.size(); i++){
        if(str[i] == '.'){
            decimalpointcount++;
            continue;
        }
        if('0'> str[i] || str[i] > '9' || decimalpointcount == 2) return {{"Wrong arguement"},{"ERROR"}};
    }
    for(int i = 1; i < command_array.size() - 1; i++){
        std::string key = command_array[i];
        if(visitedkeys.contains(key)) continue;
        visitedkeys.insert(key);
        if(!commandValidtime(key, ctx.client_fd) || !datahashmap.contains(key)){
            continue;
        }
        auto* liststr_ptr = std::get_if<std::deque<std::string>>(& datahashmap.at(key));
        if(datahashmap.contains(key)){
            if(liststr_ptr == nullptr) return {{"Operation against a key holding the wrong kind of value"}, {"WRONGTYPE"}};
            if(liststr_ptr -> empty()){
                datahashmap.erase(key);
                timerhashmap.erase(key);
                continue;
            } else{
                std::string poppedelement =  liststr_ptr -> front();
                liststr_ptr->pop_front();
                if(liststr_ptr -> empty()){
                    datahashmap.erase(key);
                    timerhashmap.erase(key);
                }
                addTowatchHashmaps(key);
                return {{key, poppedelement}, {"ARRAY"}};
            }
        }
    }
    visitedkeys.clear();
    if(transactionQueueMap.contains(ctx.client_fd)){
        return {{}, {"NULLARRAY"}};
    }
    auto nowmillisec = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    for(int i = 1; i < command_array.size() - 1; i++){
        std::string keyy = command_array[i];
        if(visitedkeys.contains(keyy)) continue;
        visitedkeys.insert(keyy);
        clientToKeyMap[ctx.client_fd].push_back(keyy);
        long long timeduration = static_cast<long long>(std::stod(command_array[command_array.size() - 1]) * 1000);
        keyToClientMap[keyy].push_back({nowmillisec, timeduration, ctx.client_fd});
        if(timeduration > 0) expiringclientset.insert({nowmillisec + timeduration, ctx.client_fd});
    }
    return {{}, {"BLOCK"}};
}


static std::vector<std::vector<std::string>> handleIncr(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() != 2){
        return {{"Exactly two arguements required!"},{"ERROR"}};
    }
    if(!datahashmap.contains(command_array[1]) || !commandValidtime(command_array[1], ctx.client_fd)){
        timerhashmap.erase(command_array[1]);
        datahashmap[command_array[1]] = "1";
        addTowatchHashmaps(command_array[1]);
        return {{"1"}, {"INTEGER"}};
    }
    auto* str_ptr = std::get_if<std::string>(& datahashmap.at(command_array[1]));
    if(str_ptr == nullptr) return {{"Operation against a key holding the wrong kind of value"}, {"WRONGTYPE"}};
    std::string str = *str_ptr;
    long long num = 0;
    const char* start = str_ptr -> data();
    const char* end = start + str_ptr -> size();
    auto [ptr, ec] = std::from_chars(start, end, num);
    if (ec != std::errc() || ptr != end) {
        return {{"value is not an integer or out of range"}, {"ERROR"}};
    }
    if(num == INT64_MAX) return {{"Increment would overflow"},{"ERROR"}};
    num++;
    std::string updated = std::to_string(num);
    *str_ptr = updated;
    addTowatchHashmaps(command_array[1]);
    return {{updated}, {"INTEGER"}};
}


static std::vector<std::vector<std::string>> handleMulti(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() != 1){
        return {{"Exactly one arguements required!"},{"ERROR"}};
    }
    if(transactionQueueMap.contains(ctx.client_fd)){
        return {{"MULTI calls can not be nested"}, {"ERROR"}};
    }
    std::deque<std::vector<std::string>> queue;
    transactionQueueMap[ctx.client_fd] = queue;
    return {{"OK"}, {"SIMPLE"}};
}

static std::vector<std::vector<std::string>> handleUnwatch(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() != 1){
        return {{"Exactly one arguements required!"},{"ERROR"}};
    }
    clientToBoolWatchMap.erase(ctx.client_fd);
    std::deque<std::string> keywatched = clientToKeyWatchMap[ctx.client_fd];
    clientToKeyWatchMap.erase(ctx.client_fd);
    for(int i = 0; i < keywatched.size(); i++){
        std::erase(keyToClientWatchMap[keywatched[i]], ctx.client_fd);
        if (keyToClientWatchMap[keywatched[i]].empty()) {
            keyToClientWatchMap.erase(keywatched[i]);
        }
    }
    return {{"OK"}, {"SIMPLE"}};
}

static std::vector<std::vector<std::string>> handleConfig(const std::vector<std::string>& command_array, CommandContext& ctx){
    if (command_array.size() < 3) return {{"Wrong number of arguments"}, {"ERROR"}};
    if(toUpper(command_array[1]) == "GET"){
        std::vector<std::string> outputarray;
        for(int i = 2; i < command_array.size(); i++){
            if(RDBmap.contains(toLower(command_array[i]))){
                outputarray.push_back(command_array[i]);
                outputarray.push_back(RDBmap[toLower(command_array[i])]);
            } else if(AOFmap.contains(toLower(command_array[i]))){
                outputarray.push_back(command_array[i]);
                outputarray.push_back(AOFmap[toLower(command_array[i])]);
            }
        }
        return {outputarray, {"ARRAY"}};
    } else if(toUpper(command_array[1]) == "SET"){
        if(command_array.size() % 2 != 0) return {{"Wrong number of arguements!"}, {"ERROR"}};
        for(int i = 2; i < command_array.size(); i+=2){
            std::string key = toLower(command_array[i]);
            if(!AOFmap.contains(key)){
               return {{"Unsupported CONFIG parameter: " + key}, {"ERROR"}};
            }
            std::string value = toLower(command_array[i+1]);
            if(key == "appendonly" && (value != "yes" && value != "no")) return {{"Invalid value: " + value + " for key: "+ key}, {"ERROR"}};

            if(key == "appendfsync" && (value != "no" && value != "everysec" && value != "always")) return {{"Invalid value: " + value + " for key: "+ key}, {"ERROR"}};
                
            if(key == "appendfilename" || key == "appenddirname") return {{"Cannot set immutable config"}, {"ERROR"}};

            if (key == "dir") {
                std::error_code ec;
                if (ec || !std::filesystem::is_directory(std::filesystem::canonical(command_array[i + 1], ec), ec)) {
                    return {{"Not a directory"}, {"ERROR"}};
                }
            }
        }
        for(int i = 2; i < command_array.size(); i+=2){
            std::string key = toLower(command_array[i]);
            std::string value = toLower(command_array[i+1]);
            if(key == "dir"){
                std::error_code ec;
                AOFmap[key] = std::filesystem::canonical(command_array[i+1], ec).string();
                continue;
            }
            AOFmap[key] = value;
        }
        return {{"OK"}, {"SIMPLE"}};
    } else{
        return {{"Invalid arguements"},{"ERROR"}};
    }
}


static std::vector<std::vector<std::string>> handleKeys(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.size() != 2) return {{"Wrong number of arguements"}, {"ERROR"}};
    std::vector<std::string> list;
    if(command_array[1] == "*"){
        long long now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        for(const auto& [key, value] : datahashmap){
            if(timerhashmap.contains(key) && timerhashmap[key] <= now_ms) continue;
            list.push_back(key);
        }
        
    }
    return {list, {"ARRAY"}};
}

static std::vector<std::vector<std::string>> handleBGREWRITEAOF(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(AOFmap["appendonly"] == "no") return {{"AOF not enabled!"}, {"ERROR"}};
    if(command_array.size() != 1) return {{"Wrong number of arguements"}, {"ERROR"}};
    std::string directorypath = AOFmap["dir"] + "/" + AOFmap["appenddirname"];
    std::string filepath = directorypath + "/" + AOFmap["appendfilename"];
    std::ifstream manifestfile(filepath + ".manifest");
    if (!manifestfile.is_open()){
        return {{"Cannot open file"}, {"ERROR"}};
    }
    std::string linetext;
    std::vector<std::string> linelist;
    while(std::getline(manifestfile, linetext)){
        if (linetext.empty()) continue;
        std::vector<std::string> strlist = split(linetext, ' ');
        if(!linetext.empty() && strlist[strlist.size() - 1] == "i"){
            linelist.push_back("file " + strlist[1] + " seq 1 type h\n");
            linelist.push_back("file " + AOFmap["appendfilename"] + ".2.incr.aof seq 2 type i\n");
            int new_aof = open((directorypath + "/" + AOFmap["appendfilename"] + ".2.incr.aof").c_str(), O_APPEND | O_RDWR | O_CREAT, 0644);
            close(aof_fd);
            aof_fd = new_aof;
        } else if(!linetext.empty() && strlist[strlist.size() - 1] == "b"){
            linelist.push_back("file " + strlist[1] + " seq 1 type h\n");
        } else{
            linelist.push_back(linetext);
        }
    }
    linelist.push_back("file " + AOFmap["appendfilename"] + ".1.tempbase.aof seq 1 type b\n");
    manifestfile.close();
    std::ofstream tempmanifextFile(filepath + ".tempmanifest", std::ios::out | std::ios::trunc);
    for (const std::string& line : linelist) {
        tempmanifextFile << line;
    }
    tempmanifextFile.close();
    pid_t pid = fork();
    if(pid == -1){
        return {{"Unable to create child process"}, {"ERROR"}};
    } else if(pid <= 0){
        //child
        int baseAOF = open((directorypath + "/" + AOFmap["appendfilename"] + ".1.tempbase.aof").c_str(), O_RDWR | O_CREAT | O_APPEND, 0644);
        if(baseAOF >= 0){
            std::string str;
            str.reserve(4096);
            str += "REDIS0011";
            std::vector<uint8_t> buffarr;
            buffarr.insert(buffarr.end(), {250, 254, 00, 251});
            std::vector<uint8_t> encoded_size = writeRDBsize(datahashmap.size());
            buffarr.insert(buffarr.end(), encoded_size.begin(), encoded_size.end());
            encoded_size = writeRDBsize(timerhashmap.size());
            buffarr.insert(buffarr.end(), encoded_size.begin(), encoded_size.end());
            for(const auto&[key, value]: datahashmap){
                
            }
            str.push_back(static_cast<char>());




            write(baseAOF, str.data(), str.size());

        }
        
    } 

    return {{"Background append only file rewriting started"}, {"SIMPLE"}};
}


const std::unordered_map<std::string, CommandFn> commandMap = {
    {"ECHO", handleEcho},
    {"PING", handlePing},
    {"SET", handleSet},
    {"GET", handleGet},
    {"RPUSH", handleRpush},
    {"LRANGE", handleLrange},
    {"LPUSH", handleLpush},
    {"LLEN", handleLlen},
    {"LPOP", handleLpop},
    {"BLPOP", handleBlpop},
    {"INCR", handleIncr},
    {"MULTI", handleMulti},
    {"UNWATCH", handleUnwatch},
    {"CONFIG", handleConfig},
    {"KEYS", handleKeys},
    {"BGREWRITEAOF", handleBGREWRITEAOF}
};

std::vector<std::vector<std::string>> executeCommands(const std::vector<std::string>& command_array, CommandContext& ctx){
    if(command_array.empty()){
        return {};
    }
    std::string cmd = command_array[0];
    std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::toupper);
    auto it = commandMap.find(cmd);
    if(it != commandMap.end()){
        std::vector<std::vector<std::string>> result = it -> second(command_array, ctx);
        if(!transactionQueueMap.contains(ctx.client_fd)){
            if(ctx.client_fd != -1 && aof_fd != -1 && result[1][0] != "ERROR" && result[1][0] != "WRONGTYPE" && result[1][0] != "NULL" && AOFmap["appendonly"] == "yes"){
                if(cmd == "SET" || cmd == "RPUSH" || cmd == "LPUSH" || cmd == "INCR" || cmd == "LPOP"){
                    std::string respstr = serializeToRESP(command_array);
                    write(aof_fd, respstr.data(), respstr.size());
                    for(int i = 0; i < ctx.numberOfBLPOP; i++){
                        std::string arrtemp = serializeToRESP({"LPOP", command_array[1]});
                        write(aof_fd, arrtemp.data(), arrtemp.size());
                    }
                    if(AOFmap["appendfsync"] == "always"){
                        fsync(aof_fd);
                    }
                } else if(cmd == "BLPOP" && result[1][0] == "ARRAY"){
                    std::string respstr = serializeToRESP({"LPOP", result[0][0]});
                    write(aof_fd, respstr.data(), respstr.size());
                    if(AOFmap["appendfsync"] == "always"){
                        fsync(aof_fd);
                    }
                }
            }
        } else{
            if(ctx.client_fd != -1 && aof_fd != -1 && result[1][0] != "ERROR" && result[1][0] != "WRONGTYPE" && result[1][0] != "NULL" && AOFmap["appendonly"] == "yes"){
                if(cmd == "SET" || cmd == "RPUSH" || cmd == "LPUSH" || cmd == "INCR" || cmd == "LPOP"){
                    if(ctx.execcommand == 1){
                        std::string arrtemp = serializeToRESP({"MULTI"});
                        write(aof_fd, arrtemp.data(), arrtemp.size());
                        ctx.execcommand = 2;
                    }
                    std::string respstr = serializeToRESP(command_array);
                    write(aof_fd, respstr.data(), respstr.size());
                    for(int i = 0; i < ctx.numberOfBLPOP; i++){
                        std::string arrtemp = serializeToRESP({"LPOP", command_array[1]});
                        write(aof_fd, arrtemp.data(), arrtemp.size());
                    }
                    ctx.numberOfBLPOP = 0;
                } else if(cmd == "BLPOP" && result[1][0] == "ARRAY"){
                    if(ctx.execcommand == 1){
                        std::string arrtemp = serializeToRESP({"MULTI"});
                        write(aof_fd, arrtemp.data(), arrtemp.size());
                        ctx.execcommand = 2;
                    }
                    std::string respstr = serializeToRESP({"LPOP", result[0][0]});
                    write(aof_fd, respstr.data(), respstr.size());
                }
            }
        }
        ctx.numberOfBLPOP = 0;
        return result;
    }
    return {{"Unknown command"},{"ERROR"}};
}

void handleExec(const std::vector<std::string>& command_array, int fd, bool transactionAlreadyExist, CommandContext& cmdctx){
    std::vector<std::vector<std::string>> output_cmd_array = {};
    if(command_array.size() != 1){
        output_cmd_array = {{"Wrong number of arguements"}, {"ERROR"}};
    } else if(transactionAlreadyExist){
        std::deque<std::string> keywatched = clientToKeyWatchMap[fd];
        clientToKeyWatchMap.erase(fd);
        for(int i = 0; i < keywatched.size(); i++){
            std::erase(keyToClientWatchMap[keywatched[i]], fd);
            if (keyToClientWatchMap[keywatched[i]].empty()) {
                keyToClientWatchMap.erase(keywatched[i]);
            }
        }
        if(clientToBoolWatchMap[fd]){
            std::string output = "*-1\r\n";
            transactionQueueMap.erase(fd);
            clientToBoolWatchMap.erase(fd);
            send(fd, output.data(), output.size(), 0);
            return;
        }
        clientToBoolWatchMap.erase(fd);
        std::string output;
        std::deque<std::vector<std::string>>& queue = transactionQueueMap[fd];
        if(queue.empty()){
            output = "*0\r\n";
            transactionQueueMap.erase(fd);
            send(fd, output.data(), output.size(), 0);
            return;
        } else{
            output = "*" + std::to_string(queue.size()) + "\r\n";
            cmdctx.execcommand = 1;
            while(!queue.empty()){
                std::vector<std::string> commandarray = queue.front();
                output_cmd_array = executeCommands(commandarray, cmdctx);
                queue.pop_front();
                output += OutputString(output_cmd_array);
            }
            if(aof_fd != -1 && AOFmap["appendonly"] == "yes" && cmdctx.execcommand == 2){
                std::string arrtemp = serializeToRESP({"EXEC"});
                write(aof_fd, arrtemp.data(), arrtemp.size());
                if(AOFmap["appendfsync"] == "always") fsync(aof_fd);
            }
            cmdctx.execcommand = 0;
            if(!output.empty()){
                transactionQueueMap.erase(fd);
                send(fd, output.data(), output.size(), 0);
                return;
            }
        }
        
    } else{
        output_cmd_array = {{"EXEC without MULTI"}, {"ERROR"}};
    }
    std::string output = OutputString(output_cmd_array);
    send(fd, output.data(), output.size(), 0);
}


void handleDiscard(const std::vector<std::string>& command_array, int fd, bool transactionAlreadyExist){
    std::vector<std::vector<std::string>> output_cmd_array = {{"Exactly one arguements required!"},{"ERROR"}};
    std::string output = "";
    if(command_array.size() == 1){
        if(!transactionAlreadyExist){
            output_cmd_array = {{"DISCARD without MULTI"}, {"ERROR"}};
        } else{
            transactionQueueMap.erase(fd);
            clientToBoolWatchMap.erase(fd);
            std::deque<std::string> keywatched = clientToKeyWatchMap[fd];
            clientToKeyWatchMap.erase(fd);
            for(int i = 0; i < keywatched.size(); i++){
                std::erase(keyToClientWatchMap[keywatched[i]], fd);
                if (keyToClientWatchMap[keywatched[i]].empty()) {
                    keyToClientWatchMap.erase(keywatched[i]);
                }
            }
            output_cmd_array = {{"OK"}, {"SIMPLE"}};
        }
        
    }
    output = OutputString(output_cmd_array);
    send(fd, output.data(), output.size(), 0);
}


void handleWatch(const std::vector<std::string>& command_array, int fd, bool transactionAlreadyExist){
    std::vector<std::vector<std::string>> output_cmd_array = {{"OK"}, {"SIMPLE"}};
    std::string output = "";
    if(command_array.size() < 2){
        output_cmd_array = {{"More than one arguements required!"},{"ERROR"}};
    } else{
        if(transactionAlreadyExist){
            clientToBoolWatchMap[fd] = true;
            output_cmd_array = {{"WATCH inside MULTI is not allowed"},{"ERROR"}};
        } else{
            for(int i = 1; i < command_array.size(); i++){
                std::deque<std::string> keys = clientToKeyWatchMap[fd];
                bool flag = false;
                for(int j = 0; j < keys.size(); j++){
                    if(keys[j] == command_array[i]){
                        flag = true;
                        break;
                    }
                }
                if(flag) continue;
                keyToClientWatchMap[command_array[i]].push_back(fd);
                if(!clientToBoolWatchMap.contains(fd)){
                    clientToBoolWatchMap[fd] = false;
                }
                clientToKeyWatchMap[fd].push_back(command_array[i]);
            }
            
        }
    }
    output = OutputString(output_cmd_array);
    send(fd, output.data(), output.size(), 0);
}


void closeEverything(int fd){
    std::deque<std::string> keylist = clientToKeyMap[fd];
    for(int i = 0; i < keylist.size(); i++){
        std::string removekey = keylist[i];
        std::erase_if(keyToClientMap[removekey], [fd](const auto& element){ return std::get<2>(element) == fd;});
        if(keyToClientMap[removekey].empty()) keyToClientMap.erase(removekey);
    }            
    clientToKeyMap.erase(fd);
    transactionQueueMap.erase(fd);
    std::deque<std::string> keywatched = clientToKeyWatchMap[fd];
    clientToKeyWatchMap.erase(fd);
    for(int i = 0; i < keywatched.size(); i++){
        std::erase(keyToClientWatchMap[keywatched[i]], fd);
        if (keyToClientWatchMap[keywatched[i]].empty()) {
            keyToClientWatchMap.erase(keywatched[i]);
        }
    }
    clientToBoolWatchMap.erase(fd);
    std::erase_if(expiringclientset, [fd](const auto& p) { return p.second == fd; });
}


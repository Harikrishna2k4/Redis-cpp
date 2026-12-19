# Redis C++ Implementation
<img width="900" height="470" alt="redis-db" src="https://github.com/user-attachments/assets/c130da48-73cd-484b-86ad-40cc6c4ff2ea" />
<br>
Redis-cpp is a single threaded and event driven Redis server built from scratch in C++ using Linux epoll and non-blocking TCP sockets. To handle multiple concurrent clients without thread overhead, it uses an incremental state machine RESP2 parser that buffers partial TCP reads and supports pipelined commands. In memory data is stored using std::variant to cleanly manage strings and double ended queues (std::deque), paired with lazy key expiration (EX/PX) and dynamic epoll_wait timeout scheduling to suspend and wake up clients during multikey blocking list operations (BLPOP) without busy waiting.


Supported Commands till now: <br>
PING, ECHO, SET (with EX / PX), GET, LPUSH, RPUSH, LRANGE, LLEN, LPOP, BLPOP

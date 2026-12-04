# miniweb

一个用 **C 语言** 写的并发静态 Web 服务器。主线程负责 `accept()`，固定大小的工作线程池处理请求，互斥锁 + 条件变量保护任务队列。代码量不大，但把 HTTP 服务器里最关键的几件事都完整走了一遍：解析、路由、静态文件、MIME、目录列表、错误页、安全校验、访问日志、优雅退出。

适合用来理解 socket / pthread 编程，也适合作为面试项目讲原理。

## 功能特性

- [x] 监听指定端口（默认 `8080`），支持 `0.0.0.0`
- [x] `Ctrl+C` / `SIGTERM` 优雅退出：停止 accept、关闭监听 fd、等待线程池排空在途请求
- [x] 解析 HTTP/1.1 请求行与请求头，支持百分号（URL）解码
- [x] 只处理 `GET`，其他方法返回 `405 Method Not Allowed` 并带 `Allow: GET`
- [x] 静态文件服务：按扩展名映射 MIME，正确设置 `Content-Length`
- [x] 目录请求优先返回 `index.html`，不存在则生成目录列表（HTML 转义 + URL 编码）
- [x] 错误页：`400`、`403`、`404`、`405`、`500`
- [x] **路径穿越防护**：语法检查 + `realpath()` 规范化 + webroot 前缀校验（可防符号链接逃逸）
- [x] 访问日志：时间、客户端 IP、请求行、状态码、响应字节数、耗时（ms）
- [x] 线程池：任务队列 + N 个工作线程，队列满时阻塞主线程
- [x] 配置文件：端口、线程数、队列长度、webroot、日志路径
- [x] 命令行覆盖：`-c` 指定配置、`-p` 覆盖端口、`-t` 覆盖线程数

## 目录结构

```
miniweb/
├── Makefile              # 构建 / 清理 / 运行 / 测试
├── miniweb.conf          # 示例配置
├── test.sh               # curl 冒烟测试脚本
├── src/
│   ├── main.c            # 命令行参数、启动入口
│   ├── server.c/.h       # 监听 socket、accept 循环、信号处理、优雅退出
│   ├── threadpool.c/.h   # 任务队列 + 工作线程
│   ├── handler.c/.h      # 请求处理、静态文件、目录列表、路径校验
│   ├── http.c/.h         # HTTP 请求行 / 请求头解析、URL 解码
│   ├── config.c/.h       # 配置文件解析
│   ├── logger.c/.h       # 线程安全的访问日志
│   ├── mime.c/.h         # 扩展名 -> Content-Type 映射
│   └── portable.h        # POSIX / MinGW 兼容层
└── webroot/              # 站点根目录
    ├── index.html
    ├── about.html
    ├── css/style.css
    └── assets/
```

## 编译与运行

需要 GCC/Clang 和 pthread（Linux/macOS 原生支持；Windows 可用 MinGW-w64 的 POSIX threads 版本）。

```bash
cd miniweb
make                       # 生成 ./miniweb
./miniweb -c ./miniweb.conf
```

Windows（MinGW-w64 POSIX threads 版本，例如 WinLibs）下用 `mingw32-make` 代替 `make`，其余命令相同。源码里有一条很薄的 `portable.h` 兼容层，所以同一份代码在 Linux / macOS / Windows 都能编译。

然后打开 <http://localhost:8080/>。

常用命令：

```bash
make debug                 # -O0 -g，方便 gdb 调试
make run                   # 编译并运行
make test                  # 跑 curl 冒烟测试（需先启动服务）
make clean                 # 清理
./miniweb -p 9090 -t 8     # 命令行覆盖端口和线程数
./miniweb -h               # 帮助
```

## 配置说明

`miniweb.conf` 使用 `key = value` 格式，`#` 开头为注释，值可以用引号包裹：

```conf
port = 8080
threads = 4
queue_size = 64
webroot = ./webroot
log = ./miniweb.log
```

相对路径会基于**配置文件所在目录**解析，所以从任意工作目录用 `-c /path/to/miniweb.conf` 启动都能正常工作。配置文件不存在时使用内置默认值，不会报错。

## 行为一览

| 请求 | 响应 |
| --- | --- |
| `GET /` | `webroot/index.html`，不存在则返回目录列表 |
| `GET /about.html` | 静态文件，`Content-Type: text/html; charset=utf-8` |
| `GET /assets/` | 目录列表（目录排前，按名称排序） |
| `GET /nope` | `404 Not Found` HTML 错误页 |
| `POST /` | `405 Method Not Allowed` + `Allow: GET` |
| `GET /../etc/passwd` | `403 Forbidden` |
| `GET /%2e%2e/%2e%2e/etc/passwd` | `403 Forbidden`（解码后再校验） |
| 畸形请求 / 超长请求头 | `400 Bad Request` |

因为每个响应都带 `Connection: close`，服务器处理完就关闭连接，实现简单且行为可预测。HTTP/1.1 客户端对此完全兼容。

### 访问日志格式

```
[2026-12-04 13:20:01] 127.0.0.1 "GET /index.html HTTP/1.1" 200 1234 3ms
```

同时输出到标准输出和配置文件指定的日志文件；多条工作线程写入由互斥锁保护。

## 路径穿越防护详解

这是面试最常被问到的点，代码里做了三层：

1. **解码**：先做百分号解码（`%2e%2e%2f` → `../`），避免用原始字符串校验被编码绕过；解码出现非法转义或 `%00` 直接 `400`。
2. **语法检查**：`has_dotdot_segment()` 逐个路径段检查 `..`，命中就 `403`。反斜杠 `\` 也直接拒绝，避免 Windows 下的路径分隔符歧义。
3. **规范化 + 前缀校验**：把 webroot 和请求路径都过一遍 `realpath()`，再确认解析后的真实路径必须以 webroot 的真实路径开头（且下一段是 `/` 或结束）。这一步同时挡住了符号链接逃逸——即使 webroot 里有人放了指向 `/etc` 的软链接，也会被判为 `403`。

`realpath()` 失败（文件不存在）返回 `404`，权限不足返回 `403`，其他情况返回 `500`。

## 线程模型

```
              ┌──────────────┐
   clients ──▶│   listen fd  │
              └──────┬───────┘
                     │ accept()          (main thread)
                     ▼
        ┌───────────────────────────┐
        │   task queue (mutex + 2   │
        │   condition variables)    │
        └────────────┬──────────────┘
                     │
       ┌─────────────┼─────────────┐
       ▼             ▼             ▼
   worker #1     worker #2     worker #N
   parse ──▶ validate ──▶ read file ──▶ send ──▶ log
```

- 队列满时主线程在 `not_full` 条件变量上等待，不会丢连接。
- `Ctrl+C` 时信号处理只翻转一个 `volatile sig_atomic_t` 标志；`select()` 最多 1 秒后返回，主线程跳出 accept 循环。
- `threadpool_destroy()` 设置 `shutdown` 并广播条件变量；工作线程先把队列里剩余任务处理完再退出，主线程 `pthread_join()` 等待全部结束。这就是“等待在途请求”。

## 已知限制

- 不支持 `POST`、CGI、HTTPS、断点续传、范围请求、缓存头。
- 每次请求都会重新打开文件，没有 sendfile / mmap 优化。
- 单进程单监听 fd，没有多进程或 epoll；并发能力由线程池大小决定。
- 日志是写文件 + 标准输出，没有做日志轮转。

## License

MIT

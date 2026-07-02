# Athenas v2.0

**HTTP Server Engine & Package Registry — Built from Scratch**

Athenas is a complete HTTP server engine and package registry built entirely from scratch in C++, without using any external libraries.

## Features

- **Dynamic Routing** — Parameters like `/package/:name/:version`
- **Middleware** — Chain handlers for auth, logging, CORS
- **Static Files** — Serve HTML, CSS, JS with MIME detection
- **Keep-Alive** — Persistent HTTP/1.1 connections
- **WebSocket** — Real-time bidirectional communication
- **Multipart** — File upload support
- **Rate Limiting** — Per-IP request throttling
- **Threading** — Concurrent connection handling

## Quick Start

```bash
# Build
build.bat

# Start server
bin\athenas-server.exe

# Default: http://localhost:4873
```

## CLI Commands

```bash
bin\athenas.exe init           # Initialize project
bin\athenas.exe install <pkg>  # Install package
bin\athenas.exe publish        # Publish to registry
bin\athenas.exe list           # List packages
bin\athenas.exe info <pkg>     # Package info
```

## API Endpoints

| Method | Endpoint | Description |
|--------|----------|-------------|
| GET | `/` | Server status |
| GET | `/-/ping` | Health check |
| GET | `/-/packages` | List all packages |
| GET | `/-/package/:name` | Get package info |
| GET | `/-/package/:name/:version` | Get specific version |
| POST | `/` | Publish package |
| POST | `/-/install` | Resolve dependencies |
| POST | `/-/upload` | Upload files |
| GET | `/-/info` | Server info |

## Dynamic Routes

```cpp
// Parameters with :param syntax
server.get("/-/package/:name", handler);
server.get("/-/package/:name/:version", handler);

// Access params in handler
std::string name = req.params["name"];
std::string version = req.params["version"];
```

## Middleware

```cpp
// Logging middleware
server.use([](HttpRequest& req, HttpResponse& res, std::function<void()> next) {
    auto start = std::chrono::steady_clock::now();
    next(); // Call next middleware/handler
    auto ms = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    std::cout << req.method << " " << req.path << " " << res.statusCode 
              << " (" << ms << "us)" << std::endl;
});

// Auth middleware
server.use([](HttpRequest& req, HttpResponse& res, std::function<void()> next) {
    if (req.headers["Authorization"] == "Bearer secret") {
        next();
    } else {
        res.setStatus(401, "Unauthorized");
        res.json("{\"error\":\"Unauthorized\"}");
    }
});
```

## Static Files

```cpp
// Set static directory
server.setStaticDir("./public");

// Files served automatically with correct MIME types
// Directory listing for index requests
```

## WebSocket

```cpp
server.onWebSocket([](WebSocket& ws) {
    // Handle new connection
    std::string msg = ws.receive();
    ws.send("Echo: " + msg);
    ws.close();
});
```

## File Upload

```bash
# Upload via multipart/form-data
curl -F "file=@myfile.txt" http://localhost:4873/-/upload
```

## Rate Limiting

```cpp
// Default: 100 requests per 60 seconds per IP
server.setRateLimit(100, 60);
```

## Architecture

```
Athenas/
├── src/
│   ├── server.cpp      # HTTP Engine (v2.0)
│   └── cli.cpp         # CLI
├── lib/
│   └── athenas.js      # JavaScript API
├── bin/                # Compiled binaries
├── registry/           # Package storage
├── public/             # Static files
└── build.bat
```

## How It Works

1. Raw TCP sockets for HTTP connections
2. Manual HTTP request/response parsing
3. Pattern-based route matching with parameters
4. Middleware chain execution
5. Thread-per-connection model
6. Built-in WebSocket protocol handling

## License

MIT

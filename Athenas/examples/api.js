/**
 * Athenas Example - Simple HTTP API
 * Demonstrates using Athenas to build a web application
 */

const Athenas = require('../lib/athenas');

// Example: Create a simple REST API
async function createAPI() {
    const http = require('http');

    const routes = {
        'GET /': (req, res) => {
            res.writeHead(200, { 'Content-Type': 'application/json' });
            res.end(JSON.stringify({
                name: 'Athenas Example API',
                version: '1.0.0',
                endpoints: ['/api/hello', '/api/time', '/api/packages']
            }));
        },

        'GET /api/hello': (req, res) => {
            res.writeHead(200, { 'Content-Type': 'application/json' });
            res.end(JSON.stringify({ message: 'Hello from Athenas!' }));
        },

        'GET /api/time': (req, res) => {
            res.writeHead(200, { 'Content-Type': 'application/json' });
            res.end(JSON.stringify({ time: new Date().toISOString() }));
        },

        'GET /api/packages': (req, res) => {
            const packages = Athenas.package.list();
            res.writeHead(200, { 'Content-Type': 'application/json' });
            res.end(JSON.stringify({ packages }));
        },

        'POST /api/packages': (req, res) => {
            let body = '';
            req.on('data', chunk => body += chunk);
            req.on('end', async () => {
                try {
                    const pkg = JSON.parse(body);
                    const result = await Athenas.package.publish();
                    res.writeHead(200, { 'Content-Type': 'application/json' });
                    res.end(JSON.stringify(result));
                } catch (e) {
                    res.writeHead(400, { 'Content-Type': 'application/json' });
                    res.end(JSON.stringify({ error: e.message }));
                }
            });
        }
    };

    const server = http.createServer((req, res) => {
        const route = `${req.method} ${req.url}`;
        if (routes[route]) {
            routes[route](req, res);
        } else {
            res.writeHead(404, { 'Content-Type': 'application/json' });
            res.end(JSON.stringify({ error: 'Not Found' }));
        }
    });

    const PORT = process.env.PORT || 3000;
    server.listen(PORT, () => {
        console.log(`[ATHENAS] Example API running on http://localhost:${PORT}`);
    });
}

// Run if executed directly
if (require.main === module) {
    createAPI().catch(console.error);
}

module.exports = { createAPI };

/**
 * Athenas Module System
 * Pure JavaScript module loader and package manager
 * No external dependencies - built from scratch
 */

(function(global) {
    'use strict';

    // ==================== Athenas Core ====================

    const Athenas = {
        version: '1.0.0',
        name: 'athenas',
        modules: {},
        cache: {},
        registry: 'http://localhost:4873',

        // ==================== Package.json Parser ====================

        parseJSON(str) {
            try {
                // Use built-in JSON parser (available in all JS environments)
                return JSON.parse(str);
            } catch (e) {
                throw new Error('Failed to parse JSON: ' + e.message);
            }
        },

        stringifyJSON(obj, indent) {
            return JSON.stringify(obj, null, indent || 2);
        },

        // ==================== File System Abstraction ====================

        fs: {
            exists(path) {
                // Works in Node.js or browser with fs
                if (typeof require !== 'undefined') {
                    try {
                        require('fs').accessSync(path);
                        return true;
                    } catch (e) {
                        return false;
                    }
                }
                return false;
            },

            read(path) {
                if (typeof require !== 'undefined') {
                    return require('fs').readFileSync(path, 'utf8');
                }
                throw new Error('No file system available');
            },

            write(path, content) {
                if (typeof require !== 'undefined') {
                    require('fs').writeFileSync(path, content, 'utf8');
                    return true;
                }
                throw new Error('No file system available');
            },

            mkdir(path) {
                if (typeof require !== 'undefined') {
                    require('fs').mkdirSync(path, { recursive: true });
                    return true;
                }
                return false;
            },

            readdir(path) {
                if (typeof require !== 'undefined') {
                    return require('fs').readdirSync(path);
                }
                return [];
            }
        },

        // ==================== HTTP Client ====================

        http: {
            async get(url) {
                if (typeof fetch !== 'undefined') {
                    const response = await fetch(url);
                    return response.json();
                }
                if (typeof require !== 'undefined') {
                    return new Promise((resolve, reject) => {
                        const http = require('http');
                        http.get(url, (res) => {
                            let data = '';
                            res.on('data', chunk => data += chunk);
                            res.on('end', () => {
                                try {
                                    resolve(JSON.parse(data));
                                } catch (e) {
                                    resolve(data);
                                }
                            });
                        }).on('error', reject);
                    });
                }
                throw new Error('No HTTP client available');
            },

            async post(url, body) {
                const jsonBody = typeof body === 'string' ? body : JSON.stringify(body);

                if (typeof fetch !== 'undefined') {
                    const response = await fetch(url, {
                        method: 'POST',
                        headers: { 'Content-Type': 'application/json' },
                        body: jsonBody
                    });
                    return response.json();
                }
                if (typeof require !== 'undefined') {
                    return new Promise((resolve, reject) => {
                        const http = require('http');
                        const urlObj = new URL(url);
                        const options = {
                            hostname: urlObj.hostname,
                            port: urlObj.port,
                            path: urlObj.pathname,
                            method: 'POST',
                            headers: {
                                'Content-Type': 'application/json',
                                'Content-Length': Buffer.byteLength(jsonBody)
                            }
                        };
                        const req = http.request(options, (res) => {
                            let data = '';
                            res.on('data', chunk => data += chunk);
                            res.on('end', () => {
                                try {
                                    resolve(JSON.parse(data));
                                } catch (e) {
                                    resolve(data);
                                }
                            });
                        });
                        req.on('error', reject);
                        req.write(jsonBody);
                        req.end();
                    });
                }
                throw new Error('No HTTP client available');
            }
        },

        // ==================== Package Manager ====================

        package: {
            // Read package.json from current directory
            read(dir) {
                const path = require('path');
                const pkgPath = dir ? `${dir}/package.json` : './package.json';
                if (Athenas.fs.exists(pkgPath)) {
                    const content = Athenas.fs.read(pkgPath);
                    return Athenas.parseJSON(content);
                }
                return null;
            },

            // Write package.json
            write(dir, pkg) {
                const pkgPath = dir ? `${dir}/package.json` : './package.json';
                Athenas.fs.write(pkgPath, Athenas.stringifyJSON(pkg, 2));
            },

            // Initialize a new package.json
            init(options = {}) {
                const pkg = {
                    name: options.name || 'my-package',
                    version: options.version || '1.0.0',
                    description: options.description || '',
                    author: options.author || '',
                    license: options.license || 'MIT',
                    dependencies: {},
                    devDependencies: {},
                    scripts: {
                        start: 'athenas server start'
                    }
                };
                this.write(null, pkg);
                return pkg;
            },

            // Install a package
            async install(name, version) {
                const pkg = this.read();
                if (!pkg) {
                    throw new Error('No package.json found. Run athenas init first.');
                }

                console.log(`[ATHENAS] Resolving ${name}...`);

                try {
                    const info = await Athenas.http.get(
                        `${Athenas.registry}/-/package/${name}`
                    );

                    console.log(`[ATHENAS] Found ${name}`);

                    // Create node_modules directory
                    const nmDir = './node_modules/' + name;
                    Athenas.fs.mkdir(nmDir);

                    // Write package info
                    this.write(nmDir, info);

                    // Update dependencies
                    pkg.dependencies[name] = `^${info.version || '1.0.0'}`;
                    this.write(null, pkg);

                    console.log(`[ATHENAS] ${name} installed successfully!`);
                    return info;
                } catch (e) {
                    console.error(`[ATHENAS] Failed to install ${name}: ${e.message}`);
                    throw e;
                }
            },

            // Publish a package
            async publish() {
                const pkg = this.read();
                if (!pkg) {
                    throw new Error('No package.json found.');
                }

                console.log(`[ATHENAS] Publishing ${pkg.name}@${pkg.version}...`);

                try {
                    const result = await Athenas.http.post(Athenas.registry, pkg);
                    console.log(`[ATHENAS] Published successfully!`);
                    return result;
                } catch (e) {
                    console.error(`[ATHENAS] Failed to publish: ${e.message}`);
                    throw e;
                }
            },

            // List installed packages
            list() {
                const nmDir = './node_modules';
                if (!Athenas.fs.exists(nmDir)) {
                    console.log('[ATHENAS] No packages installed.');
                    return [];
                }

                const packages = Athenas.fs.readdir(nmDir);
                const result = packages.map(name => {
                    const pkgPath = `${nmDir}/${name}/package.json`;
                    if (Athenas.fs.exists(pkgPath)) {
                        const pkg = Athenas.parseJSON(Athenas.fs.read(pkgPath));
                        return { name, version: pkg.version };
                    }
                    return { name, version: 'unknown' };
                });

                result.forEach(p => {
                    console.log(`  ${p.name}@${p.version}`);
                });

                return result;
            }
        },

        // ==================== Module System ====================

        require(name) {
            // Check cache
            if (this.cache[name]) {
                return this.cache[name];
            }

            // Check built-in modules
            if (this.modules[name]) {
                this.cache[name] = this.modules[name];
                return this.modules[name];
            }

            // Try to load from node_modules
            const paths = [
                `./node_modules/${name}/index.js`,
                `./node_modules/${name}/lib/index.js`,
                `./node_modules/${name}.js`
            ];

            for (const path of paths) {
                if (this.fs.exists(path)) {
                    const content = this.fs.read(path);
                    const module = { exports: {} };
                    const wrapper = (exports, require, module, __filename, __dirname) => {
                        eval(content);
                    };
                    wrapper(module.exports, this.require.bind(this), module, path, require('path').dirname(path));
                    this.cache[name] = module.exports;
                    return module.exports;
                }
            }

            throw new Error(`Module '${name}' not found`);
        },

        registerModule(name, factory) {
            this.modules[name] = factory;
        },

        // ==================== Configuration ====================

        config: {
            get(key) {
                const configPath = './.athenasrc';
                if (Athenas.fs.exists(configPath)) {
                    const config = Athenas.parseJSON(Athenas.fs.read(configPath));
                    return key ? config[key] : config;
                }
                return null;
            },

            set(key, value) {
                const configPath = './.athenasrc';
                let config = {};
                if (Athenas.fs.exists(configPath)) {
                    config = Athenas.parseJSON(Athenas.fs.read(configPath));
                }
                config[key] = value;
                Athenas.fs.write(configPath, Athenas.stringifyJSON(config, 2));
            }
        }
    };

    // ==================== Export ====================

    if (typeof module !== 'undefined' && module.exports) {
        module.exports = Athenas;
    } else if (typeof define === 'function' && define.amd) {
        define([], () => Athenas);
    } else {
        global.Athenas = Athenas;
    }

})(typeof globalThis !== 'undefined' ? globalThis : typeof self !== 'undefined' ? self : this);

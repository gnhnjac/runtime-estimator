import http.server
import socketserver
import os
import sys

PORT = 8080

class CORSHTTPRequestHandler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        # Enable CORS to allow local fetches from the browser
        self.send_header('Access-Control-Allow-Origin', '*')
        self.send_header('Access-Control-Allow-Methods', 'GET, OPTIONS')
        self.send_header('Access-Control-Allow-Headers', 'X-Requested-With, Content-Type')
        self.send_header('Cache-Control', 'no-store, no-cache, must-revalidate, max-age=0')
        super().end_headers()

    def do_OPTIONS(self):
        self.send_response(200)
        self.end_headers()

if __name__ == '__main__':
    # Set the working directory to the directory containing this script
    script_dir = os.path.dirname(os.path.abspath(__file__))
    os.chdir(script_dir)
    
    # Check if telemetry viewer is in src/ and copy it or serve it
    # We can request paths relative to root, e.g. http://localhost:8080/src/telemetry_viewer.html
    
    handler = CORSHTTPRequestHandler
    
    # Allow port reuse to prevent "Address already in use" errors on restart
    socketserver.TCPServer.allow_reuse_address = True
    
    try:
        with socketserver.TCPServer(("", PORT), handler) as httpd:
            print(f"\n==========================================================")
            print(f"  Profile-Guided Runtime Telemetry Server Launched!")
            print(f"  Viewer URL: http://localhost:{PORT}/src/telemetry_viewer.html")
            print(f"  Press Ctrl+C to terminate the server.")
            print(f"==========================================================\n")
            httpd.serve_forever()
    except KeyboardInterrupt:
        print("\n[INFO] Server stopped by user.")
        sys.exit(0)
    except Exception as e:
        print(f"[ERROR] Failed to start server: {e}")
        sys.exit(1)

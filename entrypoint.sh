#!/bin/bash
set -e

echo "Starting Frame Processor..."
python3 /app/frame_processor.py &

echo "Starting HTTP Server..."
cd /srv/frame/www
python3 -m http.server 80

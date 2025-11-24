FROM python:3.11-slim

# Install system dependencies required for OpenCV (used by ultralytics/YOLO)
RUN apt-get update && apt-get install -y \
    libgl1 \
    libglib2.0-0 \
    && rm -rf /var/lib/apt/lists/*

# Set working directory
WORKDIR /app

# Install Python dependencies
# ultralytics includes torch, opencv, etc.
# watchdog for monitoring
# Pillow for image processing
RUN pip install --no-cache-dir \
    ultralytics \
    watchdog \
    Pillow

# Create directory structure
RUN mkdir -p /srv/frame/gallery /srv/frame/www/eink /srv/frame/logs

# Copy application files
COPY frame_processor.py /app/
COPY entrypoint.sh /app/

# Make entrypoint executable
RUN chmod +x /app/entrypoint.sh

# Expose HTTP port
EXPOSE 80

# Set entrypoint
ENTRYPOINT ["/app/entrypoint.sh"]

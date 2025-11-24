import os
import time
import json
import logging
import shutil
from pathlib import Path
from typing import List, Dict, Optional
from PIL import Image, ImageOps
from watchdog.observers import Observer
from watchdog.events import FileSystemEventHandler
from ultralytics import YOLO

# Configuration
BASE_DIR = Path("/srv/frame")
GALLERY_DIR = BASE_DIR / "gallery"
WWW_DIR = BASE_DIR / "www"
EINK_DIR = WWW_DIR / "eink"
LOG_DIR = BASE_DIR / "logs"
LOG_FILE = LOG_DIR / "process_images.log"

EINK_SIZE = (800, 480)
PILLARBOX_PORTRAIT = False  # Set to True to enable pillarboxing for portrait images

# Waveshare 7-Color Palette
# White, Black, Red, Yellow, Blue, Green, Orange
PALETTE_COLORS = [
    (255, 255, 255), # White
    (0, 0, 0),       # Black
    (255, 0, 0),     # Red
    (255, 255, 0),   # Yellow
    (0, 0, 255),     # Blue
    (0, 255, 0),     # Green
    (255, 165, 0),   # Orange
]

# Setup Logging
LOG_DIR.mkdir(parents=True, exist_ok=True)
logging.basicConfig(
    filename=LOG_FILE,
    level=logging.INFO,
    format='%(asctime)s - %(levelname)s - %(message)s'
)
console_handler = logging.StreamHandler()
console_handler.setLevel(logging.INFO)
logging.getLogger().addHandler(console_handler)

class ImageProcessor:
    def __init__(self):
        try:
            self.model = YOLO('yolov8n.pt')
            logging.info("YOLO model loaded successfully.")
        except Exception as e:
            logging.error(f"Failed to load YOLO model: {e}")
            self.model = None

    def process_image(self, file_path: Path):
        try:
            logging.info(f"Processing {file_path}")
            with Image.open(file_path) as img:
                # Respect EXIF orientation
                img = ImageOps.exif_transpose(img)
                if img.mode != 'RGB':
                    img = img.convert('RGB')

                # Generate E-Ink output
                self._generate_output(img.copy(), EINK_SIZE, EINK_DIR, file_path.name)
            
            return True
        except Exception as e:
            logging.error(f"Error processing {file_path}: {e}")
            return False

    def _generate_output(self, img: Image.Image, target_size: tuple, output_dir: Path, filename: str):
        output_dir.mkdir(parents=True, exist_ok=True)
        
        # "Contain" Logic (No Crop)
        # Resize image to fit within target_size while maintaining aspect ratio
        # and center it on a white background.
        
        # Calculate scale to fit
        scale = min(target_size[0] / img.width, target_size[1] / img.height)
        new_size = (int(img.width * scale), int(img.height * scale))
        
        logging.info(f"Resizing {img.width}x{img.height} to {new_size[0]}x{new_size[1]} (Scale: {scale:.2f})")
        img = img.resize(new_size, Image.LANCZOS)
        
        # Create white background
        bg = Image.new('RGB', target_size, (255, 255, 255))
        
        # Center paste
        paste_x = (target_size[0] - new_size[0]) // 2
        paste_y = (target_size[1] - new_size[1]) // 2
        bg.paste(img, (paste_x, paste_y))
        img = bg

        # E-Ink Dithering
        # Create palette image
        palette_img = Image.new('P', (1, 1))
        flat_palette = [c for color in PALETTE_COLORS for c in color]
        # Pad to 768 values (256 colors * 3)
        flat_palette += [0] * (768 - len(flat_palette))
        palette_img.putpalette(flat_palette)
        
        # Quantize
        img = img.quantize(palette=palette_img, dither=Image.FLOYDSTEINBERG)
        
        # Save PNG for reference/web
        output_path_png = output_dir / Path(filename).with_suffix('.png')
        img.save(output_path_png)
        
        # Save RAW BIN for Arduino
        # Map palette indices to display hardware values
        # Black=0, White=1, Green=2, Blue=3, Red=4, Yellow=5, Orange=6, Clean=7
        # Our PALETTE_COLORS list:
        # 0: White (255,255,255) -> HW 1
        # 1: Black (0,0,0)       -> HW 0
        # 2: Red (255,0,0)       -> HW 4
        # 3: Yellow (255,255,0)  -> HW 5
        # 4: Blue (0,0,255)      -> HW 3
        # 5: Green (0,255,0)     -> HW 2
        # 6: Orange (255,165,0)  -> HW 6
        
        # Create a mapping table
        # PIL Quantize result indices match the order of PALETTE_COLORS
        # Map[0] (White) = 1
        # Map[1] (Black) = 0
        # Map[2] (Red)   = 4
        # Map[3] (Yellow)= 5
        # Map[4] (Blue)  = 3
        # Map[5] (Green) = 2
        # Map[6] (Orange)= 6
        
        color_map = [1, 0, 4, 5, 3, 2, 6]
        
        # Get image data as list of indices
        pixels = list(img.getdata())
        
        # Pack into bytes (2 pixels per byte)
        packed_data = bytearray()
        for i in range(0, len(pixels), 2):
            p1 = color_map[pixels[i]] if pixels[i] < len(color_map) else 1
            p2 = color_map[pixels[i+1]] if (i+1) < len(pixels) and pixels[i+1] < len(color_map) else 1
            
            # Format: High nibble = p1, Low nibble = p2?
            # Waveshare code: SendData(image[j + width*i]);
            # Usually first pixel is high nibble.
            byte_val = (p1 << 4) | p2
            packed_data.append(byte_val)
            
        output_path_bin = output_dir / Path(filename).with_suffix('.bin')
        with open(output_path_bin, 'wb') as f:
            f.write(packed_data)

    def _get_center_crop_box(self, width, height, target_aspect):
        return self._get_crop_box_from_center(width, height, target_aspect, width / 2, height / 2)

    def _get_crop_box_from_center(self, width, height, target_aspect, cx, cy):
        # Determine dimensions of the crop box
        # We want to fill the target aspect
        img_aspect = width / height
        
        if img_aspect > target_aspect:
            # Image is wider than target: height is the constraint
            new_height = height
            new_width = height * target_aspect
        else:
            # Image is taller than target: width is the constraint
            new_width = width
            new_height = width / target_aspect
            
        # Center the box on cx, cy but keep within bounds
        x1 = cx - new_width / 2
        y1 = cy - new_height / 2
        x2 = cx + new_width / 2
        y2 = cy + new_height / 2
        
        # Shift if out of bounds
        if x1 < 0:
            x2 -= x1
            x1 = 0
        if y1 < 0:
            y2 -= y1
            y1 = 0
        if x2 > width:
            x1 -= (x2 - width)
            x2 = width
        if y2 > height:
            y1 -= (y2 - height)
            y2 = height
            
        return (x1, y1, x2, y2)



# ... (existing imports)

class IndexManager:
    def __init__(self):
        pass

    def update_indexes(self):
        self._update_index(EINK_DIR, "eink_images.json", "eink", ".bin")

    def _update_index(self, directory: Path, json_filename: str, url_prefix: str, extension: str):
        if not directory.exists():
            return

        files = sorted([f.name for f in directory.glob(f"*{extension}")])
        index_data = []
        for f in files:
            index_data.append({
                "filename": f,
                "url": f"/{url_prefix}/{f}"
            })
        
        payload = {"items": index_data}
        with open(directory / json_filename, 'w') as f:
            json.dump(payload, f, indent=2)
        logging.info(f"Updated {json_filename} with {len(index_data)} items.")

class GalleryHandler(FileSystemEventHandler):
    def __init__(self, processor: ImageProcessor, indexer: IndexManager):
        self.processor = processor
        self.indexer = indexer

    def on_created(self, event):
        if event.is_directory:
            return
        filename = Path(event.src_path).name
        if filename.lower().endswith(('.png', '.jpg', '.jpeg')):
            logging.info(f"New file detected: {filename}")
            # Wait a moment for file write to complete
            time.sleep(1)
            if self.processor.process_image(Path(event.src_path)):
                self.indexer.update_indexes()

    def on_deleted(self, event):
        if event.is_directory:
            return
        filename = Path(event.src_path).name
        logging.info(f"File deleted: {filename}")
        
        # Remove outputs
        stem = Path(filename).stem
        
        eink_path = EINK_DIR / f"{stem}.png"
        if eink_path.exists():
            eink_path.unlink()
            
        bin_path = EINK_DIR / f"{stem}.bin"
        if bin_path.exists():
            bin_path.unlink()
            
        self.indexer.update_indexes()

def main():
    # Ensure directories exist
    GALLERY_DIR.mkdir(parents=True, exist_ok=True)
    EINK_DIR.mkdir(parents=True, exist_ok=True)

    processor = ImageProcessor()
    indexer = IndexManager()
    
    # Initial sync on startup
    logging.info("Performing initial sync...")
    existing_files = [f for f in GALLERY_DIR.iterdir() if f.is_file() and f.suffix.lower() in ('.png', '.jpg', '.jpeg')]
    for f in existing_files:
        # Check if outputs exist, if not process
        # Or just re-process everything to be safe? 
        # Let's check if outputs exist to save time, but re-processing ensures config changes apply.
        # For now, let's just process everything.
        processor.process_image(f)
    indexer.update_indexes()
    logging.info("Initial sync complete.")

    observer = Observer()
    handler = GalleryHandler(processor, indexer)
    observer.schedule(handler, str(GALLERY_DIR), recursive=False)
    observer.start()
    logging.info(f"Watching {GALLERY_DIR} for changes...")

    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        observer.stop()
    observer.join()

if __name__ == "__main__":
    main()

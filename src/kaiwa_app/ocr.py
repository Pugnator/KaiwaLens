from paddleocr import PaddleOCR
from ppocr.utils.logging import get_logger
import logging
import urllib3
import threading
import numpy as np
import cv2
import io
import json
from flask import Flask, request, jsonify, make_response
import uuid

urllib3.disable_warnings(urllib3.exceptions.InsecureRequestWarning)

ocrsrv = Flask(__name__, static_url_path="")
ocrsrv.config["MAX_CONTENT_LENGTH"] = 10 * 1024 * 1024
ocr = None

DESCRIPTION = "OCR Server"

ocr_results = {}


@ocrsrv.route("/ocr/<id>", methods=["GET"])
def get_image_result(id=None):
    if id is None:
        print("No ID provided")
        return jsonify({"error": "No ID provided"}), 400
    
    if id not in ocr_results:
        return jsonify({"error": "ID not found"}), 404 
    
    return jsonify(ocr_results[id]), 200


@ocrsrv.route("/ocr", methods=["POST"])
def upload():
    if not request.data:  # PUT usually has raw binary data
        print("No image uploaded")
        return jsonify({"error": "No image uploaded"}), 400

    in_memory_file = io.BytesIO(request.data)  # Read raw bytes from request
    file_bytes = np.frombuffer(in_memory_file.getvalue(), np.uint8)
    img = cv2.imdecode(file_bytes, cv2.IMREAD_COLOR)

    if img is None:
        print("Invalid image data")
        return jsonify({"error": "Invalid image data"}), 400
    
    print("Image size: ", img.shape)

    id = str(uuid.uuid4())
    thread = threading.Thread(target=process_image, args=(img, id))
    thread.start()

    response = {"message": "File uploaded successfully", "id": id}
    return jsonify(response), 200


@ocrsrv.route("/alive", methods=["GET"])
def whoami():
    return jsonify({"description": DESCRIPTION}), 200


def server():
    ocrsrv.secret_key = "super secret key"
    ocrsrv.debug = True
    ocrsrv.run(host="0.0.0.0", port=6868, debug=True, threaded=False)



def process_image(image: np.ndarray, id: str):
    print("Processing image with ID: ", id)
    global ocr
    if ocr is None:
        ocr = PaddleOCR(use_angle_cls=True, lang="japan", det_model_dir="./models")

    try:
        result = ocr.ocr(image, cls=False)
        if result is None:
            print("No OCR result")
            ocr_result_json = []
            ocr_result_json.append({
                "text": "No text detected",
                "confidence": 0.0,
                "box": [[0, 0, 0, 0]]
            })
            ocr_results[id] = [ocr_result_json]
            return
    except RuntimeError as e:
        print("OCR Error: ", e)
        ocr_result_json = []
        ocr_result_json.append({
            "text": "Error processing image",
            "confidence": 0.0,
            "box": [[0, 0, 0, 0]]
        })
        ocr_results[id] = [ocr_result_json]
        return
    
    ocr_results[id] = []
    for idx in range(len(result)):
        if result[idx] is None:
            continue
        for entry in result[idx]:
            ocr_result_json = []
            ocr_result_json.append({
                "text": entry[1][0],
                "confidence": entry[1][1],
                "box": entry[0]
            })       
            ocr_results[id].append(ocr_result_json)
    print("OCR result: ", ocr_results[id])
    return


if __name__ == "__main__":
    logger = get_logger()
    logger.setLevel(logging.ERROR)
    server()

from fastapi import FastAPI, HTTPException
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel
from datetime import datetime, timedelta
import json
import os

app = FastAPI()

# Rutas de los archivos de datos
data_file = "data.json"
state_file = "state.json"

# Asegurar que los archivos existen al iniciar
def ensure_files():
    if not os.path.exists(data_file):
        with open(data_file, "w") as f:
            json.dump([], f)
    if not os.path.exists(state_file):
        with open(state_file, "w") as f:
            json.dump({"alert": 0}, f)

ensure_files()

# Modelos de petición
class TempRequest(BaseModel):
    value: float

class AlertRequest(BaseModel):
    state: int

def read_json_file(path, default):
    try:
        with open(path, "r") as f:
            return json.load(f)
    except (json.JSONDecodeError, FileNotFoundError):
        return default

def write_json_file(path, content):
    with open(path, "w") as f:
        json.dump(content, f, indent=2)
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],  # para prototipo; en producción acotar
    allow_methods=["GET", "POST", "OPTIONS"],
    allow_credentials=True,
    allow_headers=["*"],
)
@app.post("/api/temp")
async def record_temperature(temp: TempRequest):
    # Timestamp en GMT-5
    now = datetime.utcnow() - timedelta(hours=5)
    entry = {
        "timestamp": now.strftime("%Y-%m-%dT%H:%M:%S"),
        "value": temp.value
    }

    records = read_json_file(data_file, [])
    records.append(entry)
    write_json_file(data_file, records)

    return {"message": "Temperature recorded", "record": entry}

@app.get("/api/temp")
async def get_temperatures():
    records = read_json_file(data_file, [])
    return records[-100:]

@app.post("/api/alert")
async def set_alert(alert: AlertRequest):
    if alert.state not in (0, 1):
        raise HTTPException(status_code=400, detail="state must be 0 or 1")
    write_json_file(state_file, {"alert": alert.state})
    return {"message": "Alert state updated", "state": alert.state}

@app.get("/api/alert")
async def get_alert():
    current = read_json_file(state_file, {"alert": 0})
    return {"state": current.get("alert", 0)}

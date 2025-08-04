// Componente principal del dashboard
import { TemperatureChart } from './chart.js';
import { DashboardControls } from './controls.js';
import { temperatureService } from '../services/temperature.js';
import { formatTime } from '../utils/helpers.js';
import { getConfig } from '../config/app.js';
import { StatusMonitor } from './status-monitor.js';
import { alertService } from '../services/alert.js';

export class TemperatureDashboard {
  constructor(containerId) {
    this.container = document.getElementById(containerId);
    if (!this.container) {
      throw new Error(`Container with id "${containerId}" not found`);
    }

    this.chart = null;
    this.controls = null;
    this.statusMonitor = null;
    this.elements = {};
    
    this.init();
  }

  init() {
    this.createHTML();
    this.initializeComponents();
    this.bindEvents();
    this.startDataService();
  }

  createHTML() {
    this.container.innerHTML = `
      <div class="dashboard-header">
        <h1 class="dashboard-title">Data Center Monitoring</h1>
      </div>

      <div class="dashboard-main">
        <div class="dashboard-chart-section">
          <div class="controls-panel">
            <div class="controls-grid">
              <div class="control-group">
                <label class="control-label">
                  Ventana de tiempo: <span class="control-value"><span id="windowLabel">5</span> min</span>
                </label>
                <input type="range" id="minutesRange" class="range-input" min="1" max="30" value="5" />
              </div>

              <div class="control-group">
                <label class="control-label">
                  Desplazamiento: <span class="control-value"><span id="scrollLabel">0</span> min atrás</span>
                </label>
                <input type="range" id="scrollRange" class="range-input" min="0" value="0" />
              </div>

              <div class="control-group">
                <label class="control-label">Zoom</label>
                <div class="btn-group">
                  <button id="zoomIn" class="btn">Acercar</button>
                  <button id="zoomOut" class="btn">Alejar</button>
                  <button id="resetZoom" class="btn">Restablecer</button>
                </div>
              </div>

              <div class="control-group">
                <label class="control-label">Estado</label>
                <div class="btn-group">
                  <button id="playPause" class="btn">Pausar</button>
                </div>
              </div>
            </div>
          </div>

          <div class="chart-container">
            <div class="chart-wrapper">
              <canvas id="tempChart"></canvas>
            </div>
            <div class="status-info">
              <span id="dataCount">Puntos de datos: 0</span>
              <span id="lastUpdate" class="last-update">Última actualización: --</span>
            </div>
          </div>
        </div>

        <div class="dashboard-status-section">
          <div id="statusMonitor"></div>
        </div>
      </div>
    `;

    // Obtener referencias a los elementos
    this.elements = {
      canvas: this.container.querySelector('#tempChart'),
      minutesRange: this.container.querySelector('#minutesRange'),
      scrollRange: this.container.querySelector('#scrollRange'),
      windowLabel: this.container.querySelector('#windowLabel'),
      scrollLabel: this.container.querySelector('#scrollLabel'),
      zoomIn: this.container.querySelector('#zoomIn'),
      zoomOut: this.container.querySelector('#zoomOut'),
      resetZoom: this.container.querySelector('#resetZoom'),
      playPause: this.container.querySelector('#playPause'),
      lastUpdate: this.container.querySelector('#lastUpdate'),
      dataCount: this.container.querySelector('#dataCount'),
      statusMonitor: this.container.querySelector('#statusMonitor')
    };
  }

  initializeComponents() {
    // Obtener configuración
    const chartConfig = getConfig('chart.temperature');
    const controlsConfig = getConfig('controls');
    
    // Inicializar gráfico
    this.chart = new TemperatureChart(this.elements.canvas, {
      minTemp: chartConfig.min,
      maxTemp: chartConfig.max,
      stepSize: chartConfig.step
    });

    // Inicializar controles
    this.controls = new DashboardControls(this.elements, {
      minWindow: controlsConfig.window.min,
      maxWindow: controlsConfig.window.max,
      defaultWindow: controlsConfig.window.default
    });

    // Inicializar monitor de estado
    this.statusMonitor = new StatusMonitor(this.elements.statusMonitor);
  }

  bindEvents() {
    // Eventos de los controles
    this.controls.addEventListener('windowChange', (windowMinutes) => {
      this.updateChart();
    });

    this.controls.addEventListener('scrollChange', (scrollMinutes) => {
      this.updateChart();
    });

    this.controls.addEventListener('resetZoom', () => {
      this.chart.resetZoom();
    });

    this.controls.addEventListener('pollingToggle', (isPolling) => {
      if (isPolling) {
        temperatureService.startPolling();
        alertService.startPolling();
      } else {
        temperatureService.stopPolling();
        alertService.stopPolling();
      }
    });

    // Eventos del servicio de temperatura
    temperatureService.addListener((data) => {
      this.onDataUpdate(data);
    });

    // Eventos del servicio de alertas
    alertService.addListener((state) => {
      this.onAlertUpdate(state);
    });
  }

  startDataService() {
    const pollingInterval = getConfig('polling.interval');
    temperatureService.startPolling(pollingInterval);
    alertService.startPolling(pollingInterval);
  }

  onDataUpdate(data) {
    // Actualizar información de tiempo disponible
    const timeInfo = temperatureService.getTimeSpanInfo();
    this.controls.updateScrollLimits(timeInfo.totalMinutes);
    
    // Actualizar gráfico
    this.updateChart();
    
    // Actualizar estado de la UI
    this.updateStatus(data.length, new Date());
  }

  onAlertUpdate(state) {
    if (this.statusMonitor) {
      this.statusMonitor.updateState(state);
    }
  }

  updateChart() {
    const windowMinutes = this.controls.getWindowMinutes();
    const scrollMinutes = this.controls.getScrollMinutes();
    
    // Obtener datos filtrados
    const filteredData = temperatureService.getDataInWindow(windowMinutes, scrollMinutes);
    
    // Calcular límites de tiempo para el gráfico
    let windowStart = null;
    let windowEnd = null;
    
    if (filteredData.length > 0) {
      const timeInfo = temperatureService.getTimeSpanInfo();
      if (timeInfo.latestTime) {
        windowEnd = new Date(timeInfo.latestTime.getTime() - scrollMinutes * 60000);
        windowStart = new Date(windowEnd.getTime() - windowMinutes * 60000);
      }
    }
    
    // Actualizar gráfico
    this.chart.updateData(filteredData, windowStart, windowEnd);
  }

  updateStatus(dataCount, lastUpdate) {
    if (this.elements.dataCount) {
      this.elements.dataCount.textContent = `Puntos de datos: ${dataCount}`;
    }
    
    if (this.elements.lastUpdate) {
      this.elements.lastUpdate.textContent = `Última actualización: ${formatTime(lastUpdate)}`;
    }
  }

  // Métodos públicos para control externo
  pause() {
    this.controls.togglePolling();
  }

  resume() {
    if (!this.controls.isPollingActive()) {
      this.controls.togglePolling();
    }
  }

  setWindow(minutes) {
    this.controls.setWindow(minutes);
  }

  destroy() {
    if (this.chart) {
      this.chart.destroy();
    }
    
    temperatureService.stopPolling();
    alertService.stopPolling();
    
    if (this.container) {
      this.container.innerHTML = '';
    }
  }
}

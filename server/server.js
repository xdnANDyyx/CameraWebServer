/**
 * ESP32摄像头推流服务器
 * 接收ESP32通过HTTP POST发送的JPEG帧，并通过WebSocket转发给浏览器
 */

const express = require('express');
const http = require('http');
const WebSocket = require('ws');
const cors = require('cors');

const app = express();
const server = http.createServer(app);
const wss = new WebSocket.Server({ server });

// 配置
const PORT = process.env.PORT || 3000;
const MAX_FRAME_RATE = 30; // 最大帧率限制
const FRAME_INTERVAL = 1000 / MAX_FRAME_RATE;

// 中间件
app.use(cors());
app.use(express.raw({ type: 'image/jpeg', limit: '10mb' }));
app.use(express.static('public'));

// 存储连接的摄像头和客户端
const cameras = new Map(); // cameraId -> { lastFrame, lastFrameTime, clientCount }
const clients = new Set();  // WebSocket客户端

// 统计信息
let totalFramesReceived = 0;
let serverStartTime = Date.now();

// WebSocket连接处理
wss.on('connection', (ws, req) => {
  const clientIp = req.socket.remoteAddress;
  console.log(`[${new Date().toISOString()}] Client connected: ${clientIp}`);
  clients.add(ws);

  // 发送当前可用的摄像头列表
  const cameraList = Array.from(cameras.keys()).map(id => ({
    id,
    lastSeen: cameras.get(id).lastFrameTime
  }));
  ws.send(JSON.stringify({ type: 'cameras', data: cameraList }));

  ws.on('message', (message) => {
    try {
      const data = JSON.parse(message);
      if (data.type === 'subscribe') {
        // 订阅特定摄像头
        ws.subscribedCamera = data.cameraId;
        console.log(`[${new Date().toISOString()}] Client ${clientIp} subscribed to camera: ${data.cameraId}`);
      } else if (data.type === 'unsubscribe') {
        ws.subscribedCamera = null;
      }
    } catch (e) {
      console.error('Failed to parse WebSocket message:', e);
    }
  });

  ws.on('close', () => {
    console.log(`[${new Date().toISOString()}] Client disconnected: ${clientIp}`);
    clients.delete(ws);
  });

  ws.on('error', (error) => {
    console.error(`[${new Date().toISOString()}] WebSocket error:`, error);
    clients.delete(ws);
  });
});

// 接收ESP32推流
app.post('/stream', (req, res) => {
  const cameraId = req.headers['x-camera-id'] || 'unknown';
  const timestamp = req.headers['x-timestamp'] || Date.now();

  // 更新摄像头信息
  if (!cameras.has(cameraId)) {
    console.log(`[${new Date().toISOString()}] New camera connected: ${cameraId}`);
    cameras.set(cameraId, {
      lastFrame: null,
      lastFrameTime: 0,
      clientCount: 0
    });

    // 通知所有客户端有新摄像头
    broadcastCameraList();
  }

  const camera = cameras.get(cameraId);
  const now = Date.now();

  // 帧率限制
  if (now - camera.lastFrameTime < FRAME_INTERVAL) {
    return res.status(429).send('Too many frames');
  }

  // 保存帧
  camera.lastFrame = req.body;
  camera.lastFrameTime = now;
  totalFramesReceived++;

  // 转发给订阅该摄像头的客户端
  const frameData = Buffer.from(req.body);
  const message = Buffer.concat([
    Buffer.from(JSON.stringify({
      type: 'frame',
      cameraId: cameraId,
      timestamp: timestamp
    })),
    Buffer.from([0]), // 分隔符
    frameData
  ]);

  let clientCount = 0;
  clients.forEach(client => {
    if (client.readyState === WebSocket.OPEN &&
        (!client.subscribedCamera || client.subscribedCamera === cameraId)) {
      try {
        client.send(message, { binary: true });
        clientCount++;
      } catch (e) {
        console.error('Failed to send frame to client:', e);
      }
    }
  });

  camera.clientCount = clientCount;

  // 发送响应
  res.status(200).send({
    status: 'ok',
    viewers: clientCount,
    timestamp: now
  });

  // 定期打印统计信息
  if (totalFramesReceived % 100 === 0) {
    const uptime = (Date.now() - serverStartTime) / 1000;
    const avgFps = totalFramesReceived / uptime;
    console.log(`[${new Date().toISOString()}] Stats: Cameras=${cameras.size}, Clients=${clients.size}, ` +
                `Total Frames=${totalFramesReceived}, Avg FPS=${avgFps.toFixed(2)}`);
  }
});

// 获取服务器状态
app.get('/api/status', (req, res) => {
  const uptime = (Date.now() - serverStartTime) / 1000;
  const avgFps = totalFramesReceived / uptime;

  res.json({
    uptime: uptime.toFixed(2) + 's',
    cameras: Array.from(cameras.keys()).map(id => ({
      id,
      viewers: cameras.get(id).clientCount,
      lastFrame: new Date(cameras.get(id).lastFrameTime).toISOString()
    })),
    clients: clients.size,
    totalFrames: totalFramesReceived,
    avgFps: avgFps.toFixed(2)
  });
});

// 广播摄像头列表
function broadcastCameraList() {
  const cameraList = Array.from(cameras.keys()).map(id => ({
    id,
    lastSeen: cameras.get(id).lastFrameTime
  }));

  const message = JSON.stringify({ type: 'cameras', data: cameraList });

  clients.forEach(client => {
    if (client.readyState === WebSocket.OPEN) {
      try {
        client.send(message);
      } catch (e) {
        console.error('Failed to send camera list:', e);
      }
    }
  });
}

// 清理长时间未更新的摄像头
setInterval(() => {
  const now = Date.now();
  const timeout = 30000; // 30秒超时

  cameras.forEach((camera, cameraId) => {
    if (now - camera.lastFrameTime > timeout) {
      console.log(`[${new Date().toISOString()}] Camera timeout: ${cameraId}`);
      cameras.delete(cameraId);
      broadcastCameraList();
    }
  });
}, 10000);

// 启动服务器
server.listen(PORT, () => {
  console.log('=================================');
  console.log('ESP32 Camera Stream Server');
  console.log('=================================');
  console.log(`Server running on http://0.0.0.0:${PORT}`);
  console.log(`Viewer page: http://localhost:${PORT}`);
  console.log(`API status: http://localhost:${PORT}/api/status`);
  console.log('=================================');
  console.log('\nWaiting for camera connections...\n');
});

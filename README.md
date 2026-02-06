# ESP32 远程摄像头监控系统

将ESP32-CAM本地视频流推送到远程服务器，支持在任意浏览器中实时查看。

## 系统架构

```
ESP32-CAM                    Node.js服务器              浏览器客户端
   |                              |                         |
   |--HTTP POST (JPEG帧)--------->|                         |
   |                              |                         |
   |                              |--WebSocket (JPEG帧)---->|
   |                              |                         |
   |<------------响应-------------|                         |
```

## 快速开始

### 1. 服务器端设置

```bash
# 进入server目录
cd server

# 安装依赖
npm install

# 启动服务器
npm start
```

服务器将在 `http://localhost:3000` 启动

### 2. ESP32端配置

编辑 `CameraWebServer.ino` 文件，修改以下配置：

```cpp
// WiFi配置
const char *ssid = "你的WiFi名称";
const char *password = "你的WiFi密码";

// 服务器配置
const char *serverHost = "192.168.1.100";  // 改为你的服务器IP
const int serverPort = 3000;                // 服务器端口
const char *serverPath = "/stream";         // 推流路径

// 推流帧率（毫秒）
const unsigned long streamInterval = 100;   // 100ms = 10 FPS
```

### 3. 上传到ESP32

1. 在Arduino IDE中打开 `CameraWebServer.ino`
2. 选择正确的开发板（如：AI Thinker ESP32-CAM）
3. 选择正确的COM端口
4. 点击上传

### 4. 查看视频

在浏览器中访问：
- 本地：`http://localhost:3000`
- 局域网：`http://[服务器IP]:3000`
- 互联网：`http://[你的域名]:3000`（需要配置端口转发）

## 配置参数说明

### ESP32端

| 参数 | 说明 | 默认值 | 推荐值 |
|------|------|--------|--------|
| `serverHost` | 服务器地址 | 192.168.1.100 | 你的服务器IP |
| `serverPort` | 服务器端口 | 3000 | 3000 |
| `serverPath` | 推流路径 | /stream | /stream |
| `streamInterval` | 推流间隔(ms) | 100 | 100-200 |
| `jpeg_quality` | JPEG质量(1-31) | 10 | 10-15 |
| `frame_size` | 分辨率 | FRAMESIZE_QVGA | QVGA/VGA |

### 服务器端

| 环境变量 | 说明 | 默认值 |
|----------|------|--------|
| PORT | HTTP服务器端口 | 3000 |

## 帧率优化

根据网络条件调整推流间隔：

```cpp
// 高质量/慢速网络
const unsigned long streamInterval = 200;  // 5 FPS

// 中等质量/网络
const unsigned long streamInterval = 100;  // 10 FPS

// 低质量/快速网络
const unsigned long streamInterval = 50;   // 20 FPS
```

调整JPEG质量：

```cpp
// 在setup()中修改
config.jpeg_quality = 10;  // 1-31，数值越小质量越高
s->set_framesize(s, FRAMESIZE_QVGA);  // 分辨率：QVGA(320x240), VGA(640x480)
```

## 远程访问配置

### 方案1：局域网访问

确保设备和服务器在同一局域网，使用服务器IP访问。

### 方案2：互联网访问

1. **配置路由器端口转发**
   - 外部端口：3000
   - 内部IP：服务器IP
   - 内部端口：3000

2. **使用动态DNS服务**
   - 注册DDNS服务（如no-ip, duckdns）
   - 配置路由器DDNS设置

3. **访问地址**
   - `http://[你的域名]:3000`

### 方案3：云服务器部署

1. 购买云服务器（阿里云、腾讯云等）
2. 部署Node.js服务器
3. 配置安全组开放3000端口
4. ESP32连接互联网，推流到云服务器

## API接口

### 获取服务器状态

```bash
GET http://localhost:3000/api/status
```

响应：
```json
{
  "uptime": "123.45s",
  "cameras": [
    {
      "id": "30:AE:A4:XX:XX:XX",
      "viewers": 2,
      "lastFrame": "2026-02-03T14:30:00.000Z"
    }
  ],
  "clients": 2,
  "totalFrames": 12345,
  "avgFps": "9.87"
}
```

## 故障排除

### ESP32无法连接服务器

1. 检查WiFi是否连接成功
2. 确认服务器IP和端口正确
3. 检查防火墙是否允许ESP32访问
4. 查看串口监视器错误信息

### 视频卡顿/延迟高

1. 降低推流帧率（增加streamInterval）
2. 降低JPEG质量或分辨率
3. 检查网络带宽
4. 使用有线网络连接服务器

### 浏览器无法连接

1. 检查服务器是否正在运行
2. 确认端口3000未占用
3. 检查浏览器控制台错误信息

## 生产环境部署

### 使用PM2守护进程

```bash
npm install -g pm2
pm2 start server.js --name esp32-camera
pm2 save
pm2 startup
```

### Nginx反向代理

```nginx
server {
    listen 80;
    server_name your-domain.com;

    location / {
        proxy_pass http://localhost:3000;
        proxy_http_version 1.1;
        proxy_set_header Upgrade $http_upgrade;
        proxy_set_header Connection "upgrade";
        proxy_set_header Host $host;
    }
}
```

### 使用Docker部署

```dockerfile
FROM node:18-alpine
WORKDIR /app
COPY package*.json ./
RUN npm install --production
COPY . .
EXPOSE 3000
CMD ["node", "server.js"]
```

## 网络安全建议

1. **添加身份验证**
   - 在服务器端添加JWT验证
   - ESP32推流时携带认证token

2. **使用HTTPS**
   - 配置SSL证书（Let's Encrypt）
   - ESP32使用HTTPS推流

3. **限制访问**
   - 使用防火墙限制可访问的IP
   - 添加API密钥验证

## 许可证

MIT License

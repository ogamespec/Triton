# Тритон web — the whole stack is one dependency-free Node process.
# Zero npm packages: the image build only copies files, so it never depends
# on a registry being reachable.
FROM node:24-alpine

ENV NODE_ENV=production \
    TZ=Europe/Moscow \
    PORT=8080 \
    DATA_DIR=/data

WORKDIR /srv/triton

COPY backend/ ./backend/
COPY frontend/ ./frontend/

RUN mkdir -p /data

EXPOSE 8080

HEALTHCHECK --interval=30s --timeout=5s --start-period=10s \
  CMD node -e "fetch('http://127.0.0.1:'+(process.env.PORT||8080)+'/api/meta').then(r=>process.exit(r.ok?0:1)).catch(()=>process.exit(1))"

CMD ["node", "backend/server.js"]

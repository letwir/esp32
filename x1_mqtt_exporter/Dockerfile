FROM python:3.12-slim
ENV PYTHONUNBUFFERED=1 PYTHONDONTWRITEBYTECODE=1 PIP_NO_CACHE_DIR=1
WORKDIR /app
COPY requirements.txt ./
RUN pip install --no-cache-dir -r requirements.txt \
    && groupadd --gid 10001 exporter \
    && useradd --uid 10001 --gid 10001 --no-create-home --shell /usr/sbin/nologin exporter
COPY --chown=10001:10001 exporter.py ./
USER 10001:10001
EXPOSE 9108
CMD ["python", "exporter.py"]

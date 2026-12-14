FROM debian:13-slim
RUN apt-get update && \
		apt-get install -y \
		gcc \
		make \
		vim \
		openssl \
		procps \
		iproute2 \
		ca-certificates && \
		rm -rf /var/lib/apt/lists/*
									WORKDIR /bcc264
									CMD ["/bin/bash"]

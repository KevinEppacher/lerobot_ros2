FROM ghcr.io/prefix-dev/pixi:0.85.0

ARG USER_UID=1000
ARG USER_GID=1000

RUN groupmod -g "$USER_GID" ubuntu && usermod -u "$USER_UID" -g "$USER_GID" ubuntu && \
    apt-get update && apt-get install -y --no-install-recommends \
        sudo git bash-completion v4l-utils libglx-mesa0 libegl-mesa0 libgl1-mesa-dri && \
    echo 'ubuntu ALL=(ALL) NOPASSWD:ALL' > /etc/sudoers.d/ubuntu && \
    chmod 0440 /etc/sudoers.d/ubuntu && rm -rf /var/lib/apt/lists/*

ENV LANG=C.UTF-8 LC_ALL=C.UTF-8 PATH="/home/ubuntu/.pixi/bin:${PATH}"
COPY scripts/bash/init_pixi.bash /usr/local/bin/pixi_dev_init.sh

USER ubuntu
RUN pixi global install pixi-ros==0.7.0

WORKDIR /app
RUN echo 'source /app/.config/dev/scripts/bash/.bash_aliases' >> ~/.bashrc && \
    echo 'source /usr/local/bin/pixi_dev_init.sh' >> ~/.bashrc

ENTRYPOINT []
CMD ["/bin/bash"]

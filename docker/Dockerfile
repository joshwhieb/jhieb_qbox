FROM ubuntu:24.04

RUN apt update

RUN apt install arch-install-scripts -y
RUN apt install autoconf -y
RUN apt install binfmt-support -y
RUN apt install bison -y
RUN apt install btrfs-progs -y
RUN apt install bzip2 -y
RUN apt install ca-certificates -y
RUN apt install cmake -y
RUN apt install cpio -y
RUN apt install cryptsetup-bin -y
RUN apt install debootstrap -y
RUN apt install device-tree-compiler -y
RUN apt install dosfstools -y
RUN apt install e2fsprogs -y
RUN apt install fdisk -y
RUN apt install file -y
RUN apt install flex -y
RUN apt install g++ -y
RUN apt install gdb -y
RUN apt install git -y
RUN apt install gnupg -y
RUN apt install gzip -y
RUN apt install kmod -y
RUN apt install libasio-dev -y
RUN apt install libbz2-dev -y
RUN apt install libelf-dev -y
RUN apt install libepoxy-dev -y
RUN apt install libfdt-dev -y
RUN apt install libgcrypt-dev -y
RUN apt install libglib2.0-dev -y
RUN apt install libjpeg-dev -y
RUN apt install libpixman-1-dev -y
RUN apt install libsdl2-dev -y
RUN apt install libvirglrenderer-dev -y
RUN apt install lzma -y
RUN apt install liblzma-dev -y
RUN apt install meson -y
RUN apt install ninja-build -y
RUN apt install ocl-icd-opencl-dev -y
RUN apt install pkg-config -y
RUN apt install python3 -y
RUN apt install python3-dev -y
RUN apt install python3-numpy -y
RUN apt install python3-pip -y
RUN apt install python3-venv -y
RUN apt install qemu-user-static -y
RUN apt install sbsigntool -y
RUN apt install squashfs-tools -y
RUN apt install systemd-container -y
RUN apt install tar -y
RUN apt install sudo -y
RUN apt install systemd-boot -y
RUN apt install systemd-ukify -y
RUN apt install unzip -y
RUN apt install util-linux -y
RUN apt install vim -y
RUN apt install xfsprogs -y
RUN apt install xz-utils -y
RUN apt install zypper -y


# User addition for vscode remote container development.
#ARG USERNAME=administrator
#ARG USER_UID=1001
#ARG USER_GID=1000

# Create the user
#RUN groupadd --gid $USER_GID $USERNAME
#RUN useradd --uid $USER_UID --gid $USER_GID -m $USERNAME
#RUN echo $USERNAME ALL=\(root\) NOPASSWD:ALL > /etc/sudoers.d/$USERNAME
#RUN usermod -aG sudo $USERNAME
#RUN chmod 0440 /etc/sudoers.d/$USERNAME
#RUN mkdir -p /home/$USERNAME/.vscode-server/extensions \
#        /home/$USERNAME/.vscode-server-insiders/extensions \
#    && chown -R $USERNAME \
#        /home/$USERNAME/.vscode-server \
#        /home/$USERNAME/.vscode-server-insiders


RUN echo "ubuntu:ubuntu" | chpasswd
RUN usermod -aG sudo ubuntu
RUN echo "ubuntu ALL=(ALL) NOPASSWD:ALL" >> /etc/sudoers

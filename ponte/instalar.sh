#!/data/data/com.termux/files/usr/bin/bash
# Instala a ponte do Lumen no Termux. Rode uma vez so.
set -u
RAIZ="${PONTE_RAIZ:-https://raw.githubusercontent.com/eualexsantos1353-code/androidtv/main/ponte}"
echo "1 de 3: instalando os programas (pode demorar uns minutos)..."
export DEBIAN_FRONTEND=noninteractive
{ apt-get update && apt-get full-upgrade -y -o Dpkg::Options::=--force-confnew && apt-get install -y android-tools curl jq net-tools; } < /dev/null > "$HOME/instalar.log" 2>&1
for p in adb curl jq; do command -v "$p" >/dev/null || { echo "Faltou instalar: $p. Manda um print disso pro Claude."; exit 1; }; done
echo "2 de 3: baixando a ponte..."
curl -fsSL -m 60 -o "$HOME/ponte.novo" "$RAIZ/ponte.sh" && bash -n "$HOME/ponte.novo" || { echo "Nao consegui baixar. Confere o Wi-Fi e roda de novo."; exit 1; }
mv "$HOME/ponte.novo" "$HOME/ponte.sh"
mkdir -p "$HOME/.termux/boot"
printf '#!/data/data/com.termux/files/usr/bin/sh\ntermux-wake-lock\nexec bash "$HOME/ponte.sh" ligar >> "$HOME/ponte.log" 2>&1\n' > "$HOME/.termux/boot/ponte"
chmod 700 "$HOME/.termux/boot/ponte"
echo "3 de 3: configurando..."
exec bash "$HOME/ponte.sh" configurar < /dev/tty

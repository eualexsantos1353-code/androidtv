#!/data/data/com.termux/files/usr/bin/bash
# Ponte do Lumen: instala a versao nova na TV pela rede (ADB) e conversa pelo Telegram.
#   bash ponte.sh configurar | agora | achar | ligar | parar
set -u
VERSAO=2
APP="app.stremioorigin.tv"
REPO="eualexsantos1353-code/androidtv"
RAIZ="${PONTE_RAIZ:-https://raw.githubusercontent.com/$REPO/main/ponte}"
API="${PONTE_API:-https://api.telegram.org}"; GH="${PONTE_GH:-https://github.com}"
DIR="$HOME/.ponte-lumen"; CONF="$DIR/conf"; FEITO="$DIR/instalada"
mkdir -p "$DIR"; chmod 700 "$DIR"
TV_IP=""; TG_TOKEN=""; TG_CHAT=""
[ -f "$CONF" ] && . "$CONF"

diz() { echo "$(date '+%d/%m %H:%M') $*"; }
# o token vai pela entrada do curl, para nao aparecer na lista de processos
tg() { local m=$1; shift; printf 'url = "%s/bot%s/%s"\n' "$API" "$TG_TOKEN" "$m" | curl -sS -K - "$@" 2>/dev/null; }
avisa() { diz "$1"; [ -n "$TG_TOKEN" ] && [ -n "$TG_CHAT" ] && tg sendMessage -m 20 --data-urlencode "chat_id=$TG_CHAT" --data-urlencode "text=$1" >/dev/null; return 0; }
guarda() { ( umask 077; printf 'TV_IP=%q\nTG_TOKEN=%q\nTG_CHAT=%q\n' "$TV_IP" "$TG_TOKEN" "$TG_CHAT" > "$CONF" ); }

meu_ip() { ifconfig 2>/dev/null | grep -A1 '^wlan0' | grep -oE 'inet [0-9.]+' | cut -d' ' -f2; }
procura_tv() { # quem responde na porta do ADB, na mesma rede
  local eu base i; eu=${PONTE_EU:-$(meu_ip)}; [ -n "$eu" ] || return 1; base=${eu%.*}
  for i in $(seq 1 254); do [ "$base.$i" = "$eu" ] || ( timeout 2 bash -c "exec 3<>/dev/tcp/$base.$i/5555" 2>/dev/null && echo "$base.$i" ) & [ $((i % 64)) = 0 ] && wait; done; wait; }
tv_ok() { adb connect "$TV_IP:5555" >/dev/null 2>&1; [ "$(adb -s "$TV_IP:5555" get-state 2>/dev/null)" = "device" ]; }

usando() { # TV acordada com o Lumen na frente: instalar agora fecharia o app
  local o; o=$(timeout 15 adb -s "$TV_IP:5555" shell 'dumpsys power | grep -m1 mWakefulness=; dumpsys activity activities | grep -m1 -E "topResumedActivity|mResumedActivity"' 2>/dev/null)
  grep -q 'mWakefulness=Awake' <<<"$o" && grep -q "$APP/" <<<"$o"; }
achar() { # o IP da TV mudou: procura quem ja autorizou este aparelho e tem o Lumen
  local ip; for ip in $(procura_tv | sort -u); do
    TV_IP=$ip; tv_ok && [ -n "$(timeout 10 adb -s "$ip:5555" shell pm path "$APP" 2>/dev/null)" ] && { guarda; diz "Achei a TV em $ip."; return 0; }; done
  diz "Nao achei a TV na rede."; return 1; }

configurar() {
  echo; echo "Liga a TV e deixa a depuracao pela rede ativada nela."
  read -r -p "Aperta Enter quando estiver ligada. " _
  echo "Procurando a TV..."; local ach; ach=$(procura_tv | sort -u)
  if [ "$(grep -c . <<<"$ach")" = 1 ]; then TV_IP=$ach; echo "Achei: $TV_IP"
  else [ -n "$ach" ] && { echo "Achei mais de um:"; echo "$ach"; } || echo "Nao achei sozinho."
    read -r -p "Digita o IP da TV (Configuracoes > Rede): " TV_IP; fi
  [[ "$TV_IP" =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ ]] || { echo "Esse IP nao parece certo. Roda de novo: bash ponte.sh configurar"; exit 1; }
  echo "Olha a TV: marca Sempre permitir e aceita."; local i
  for i in $(seq 1 30); do tv_ok && break; sleep 2; done
  tv_ok && echo "TV conectada." || echo "A TV ainda nao aceitou. Pode seguir, eu tento de novo depois."
  echo; echo "Cola o token do bot (nao aparece na tela). So Enter para ficar sem Telegram."
  read -r -s -p "Token: " TG_TOKEN; echo; TG_TOKEN=${TG_TOKEN//[[:space:]]/}; TG_CHAT=""
  if [ -n "$TG_TOKEN" ]; then
    [ "$(tg getMe -m 20 | jq -r '.ok // false')" = true ] || { echo "O Telegram nao aceitou esse token. Roda de novo: bash ponte.sh configurar"; exit 1; }
    local cod=$((RANDOM % 9000 + 1000)); echo "No Telegram, manda este numero para o seu bot: $cod"
    for i in $(seq 1 60); do TG_CHAT=$(tg getUpdates -m 20 -d timeout=2 | jq -r --arg c "$cod" '[.result[]? | select(.message.text == $c and .message.chat.type == "private") | .message.chat.id] | last // empty'); [ -n "$TG_CHAT" ] && break; sleep 1; done
    tg getUpdates -m 20 -d timeout=0 | jq -r "[.result[]?.update_id] | (max // -1) + 1" > "$DIR/offset"
    [ -n "$TG_CHAT" ] && avisa "Ponte ligada. Me manda: status, atualizar ou ajuda." || { echo "Nao recebi o numero. Roda de novo: bash ponte.sh configurar"; exit 1; }
  fi
  guarda; parar >/dev/null; nohup bash "$HOME/ponte.sh" ligar >> "$HOME/ponte.log" 2>&1 &
  sleep 1; echo; echo "PRONTO. A ponte esta ligada. Pode sair do Termux, mas nao fecha ele."
}

agora() { # uma instalacao por vez, mesmo com o HomeDesk pedindo junto
  local t="$DIR/trava" p rc; p=$(cat "$t" 2>/dev/null)
  if [ -n "$p" ] && [ "$p" != $$ ] && kill -0 "$p" 2>/dev/null && [ -z "$(find "$t" -mmin +20 2>/dev/null)" ]; then diz "Ja tem uma instalacao em andamento."; return 1; fi
  echo $$ > "$t"; instala "$@"; rc=$?; rm -f "$t"; return $rc; }
instala() { # $1 = pedido: responde sempre
  local ped=${1:-} j ver url sha apk saida
  [ -f "$CONF" ] && . "$CONF" # o IP pode ter mudado com a ponte ligada
  [ -n "$TV_IP" ] || { diz "Falta configurar"; return 1; }
  r() { if [ -n "$ped" ]; then avisa "$1"; else diz "$1"; fi; }
  j=$(curl -fsSL -m 30 "$GH/$REPO/releases/latest/download/lumen.json") || { r "O GitHub nao respondeu."; return 1; }
  ver=$(jq -r '.version // empty' <<<"$j"); url=$(jq -r '.ipkUrl // empty' <<<"$j"); sha=$(jq -r '.ipkHash.sha256 // empty' <<<"$j")
  [[ "$ver" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { r "Resposta estranha do GitHub."; return 1; }
  case "$url" in "$GH/$REPO/releases/download/"*) ;; *) r "Endereco inesperado, nao vou baixar."; return 1;; esac
  if [ "$(cat "$FEITO" 2>/dev/null)" = "$ver" ]; then r "A TV ja esta na $ver."; return 0; fi
  # versao que ele trocou por outra: so volta a instalar se ele pedir
  if [ -z "$ped" ] && [ "$(cat "$DIR/segura" 2>/dev/null)" = "$ver" ]; then return 0; fi
  if ! tv_ok; then r "Saiu a $ver, mas a TV esta desligada ou nao autorizou. Tento de novo depois."; return 1; fi
  if [ -z "$ped" ] && usando; then
    [ "$(cat "$DIR/espera" 2>/dev/null)" = "$ver" ] || { echo "$ver" > "$DIR/espera"; diz "Saiu a $ver. Espero voce sair do Lumen para instalar."; }
    return 2; fi
  apk="$DIR/lumen.apk"; curl -fsSL -m 600 -o "$apk" "$url" || { r "Nao consegui baixar a $ver."; return 1; }
  if [ "$(sha256sum "$apk" | cut -d' ' -f1)" != "$sha" ]; then rm -f "$apk"; r "O APK da $ver veio com defeito. Nao instalei."; return 1; fi
  saida=$(adb -s "$TV_IP:5555" install -r "$apk" 2>&1); rm -f "$apk"
  if grep -q Success <<<"$saida"; then echo "$ver" > "$FEITO"; rm -f "$DIR/segura" "$DIR/espera"; avisa "Lumen $ver instalado na TV."; return 0; fi
  saida="Nao consegui instalar a $ver na TV: $(tail -n 1 <<<"$saida")"
  if [ -z "$ped" ] && [ "$(cat "$DIR/falhou" 2>/dev/null)" = "$ver" ]; then diz "$saida"; else echo "$ver" > "$DIR/falhou"; avisa "$saida"; fi # (sozinha, um aviso so por versao)
  return 1; }

status() { local tv esp; tv_ok && tv="ligada" || tv="desligada ou sem responder"; esp=$(df -h "$HOME" | awk 'NR==2{print $4}'); avisa "Ponte no ar (versao $VERSAO).
TV: $tv
Lumen que eu instalei: $(cat "$FEITO" 2>/dev/null || echo nenhum ainda)
Espaco livre: $esp"; }
melhorar() { local n="$DIR/novo.sh"; if curl -fsSL -m 60 -o "$n" "$RAIZ/ponte.sh" && grep -q '^VERSAO=' "$n" && bash -n "$n"; then
    if cmp -s "$n" "$HOME/ponte.sh"; then rm -f "$n"; avisa "Ja estou na ultima versao."; return; fi
    mv "$n" "$HOME/ponte.sh"; avisa "Me atualizei. Ja volto."; rm -f "$DIR/pid"; exec bash "$HOME/ponte.sh" ligar; else rm -f "$n"; avisa "Nao consegui me atualizar."; fi; }
ouve() { # espera mensagens por ate 50 s; so obedece ao dono
  [ -n "$TG_TOKEN" ] || { sleep 50; return; }
  local r t c id; r=$(tg getUpdates -m 65 -d timeout=50 -d "offset=$(cat "$DIR/offset" 2>/dev/null || echo 0)"); [ "$(jq -r '.ok // false' <<<"$r" 2>/dev/null)" = true ] || { sleep 20; return; }
  while IFS=$'\t' read -r id c t; do [ -n "$id" ] || continue; echo $((id + 1)) > "$DIR/offset"; [ "$c" = "$TG_CHAT" ] || continue
    case "${t#/}" in status*) status;; atualizar*) avisa "Olhando..."; agora pedido;; melhorar*) melhorar;; *) avisa "Eu entendo:
status: como esta a TV e a ponte
atualizar: instalar a versao nova do Lumen agora
melhorar: atualizar a propria ponte";; esac
  done < <(jq -r '.result[] | [.update_id, (.message.chat.id // 0), ((.message.text // "") | ascii_downcase | gsub("[\\t\\n]"; " "))] | @tsv' <<<"$r"); }

vivo() { local p; p=$(cat "$DIR/pid" 2>/dev/null) && [ -n "$p" ] && [ "$p" != $$ ] && kill -0 "$p" 2>/dev/null && grep -qa ponte.sh "/proc/$p/cmdline" 2>/dev/null; }
parar() { if vivo; then kill "$(cat "$DIR/pid")"; echo "Ponte parada."; else echo "Ela ja estava parada."; fi; rm -f "$DIR/pid"; }
ligar() { if vivo; then echo "A ponte ja esta ligada."; return; fi; echo $$ > "$DIR/pid"; command -v termux-wake-lock >/dev/null && termux-wake-lock
  [ -f "$HOME/ponte.log" ] && tail -n 300 "$HOME/ponte.log" > "$DIR/log" && cat "$DIR/log" > "$HOME/ponte.log"; diz "Ponte ligada."
  local prox=0; while true; do if [ "$(date +%s)" -ge "$prox" ]; then agora; [ $? = 2 ] && prox=$(($(date +%s) + 180)) || prox=$(($(date +%s) + 900)); fi; ouve; done; }

case "${1:-}" in configurar) configurar ;; agora) agora "${2:-}" ;; achar) achar ;; ligar) ligar ;; parar) parar ;; *) echo "Use: configurar, agora, achar, ligar ou parar" ;; esac

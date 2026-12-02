// ===== Dino Runner + Reaction Tester (Serial Monitor version) =====
// Jump button on D2, 3104 button on D3 (each wired to GND, uses INPUT_PULLUP)
// Tap 3104 = switch game / menu.  Hold 3104 for 2 s = turn off (sleep).  Press 3104 = turn on.
// Open the Serial Monitor at 115200 baud.

#include <avr/sleep.h>

const int JUMP_PIN = 2;
const int MODE_PIN = 3;    // D3 is also an interrupt pin, so it can wake the Mega
const int LED_PIN  = 13;
const unsigned long HOLD_TO_SLEEP_MS = 2000;

// ---------- Debounced buttons ----------
struct Button {
  int pin;
  bool stable;
  bool lastRead;
  unsigned long lastChange;
  unsigned long pressStart;
  bool longFired;
};

Button jumpBtn = {JUMP_PIN, HIGH, HIGH, 0, 0, false};
Button modeBtn = {MODE_PIN, HIGH, HIGH, 0, 0, false};
const unsigned long DEBOUNCE_MS = 20;

// Returns true once, at the moment a button is pressed
bool wasPressed(Button &b) {
  bool reading = digitalRead(b.pin);
  unsigned long now = millis();
  if (reading != b.lastRead) {
    b.lastRead = reading;
    b.lastChange = now;
  }
  if (now - b.lastChange >= DEBOUNCE_MS && reading != b.stable) {
    b.stable = reading;
    return b.stable == LOW;
  }
  return false;
}

// For the 3104: returns 1 = short tap (on release), 2 = held for 2 s, 0 = nothing
int modeEvent(Button &b) {
  bool reading = digitalRead(b.pin);
  unsigned long now = millis();
  if (reading != b.lastRead) {
    b.lastRead = reading;
    b.lastChange = now;
  }
  if (now - b.lastChange >= DEBOUNCE_MS && reading != b.stable) {
    b.stable = reading;
    if (b.stable == LOW) {            // just pressed
      b.pressStart = now;
      b.longFired = false;
    } else if (!b.longFired) {        // released before 2 s
      return 1;
    }
  }
  if (b.stable == LOW && !b.longFired && now - b.pressStart >= HOLD_TO_SLEEP_MS) {
    b.longFired = true;
    return 2;
  }
  return 0;
}

// ---------- Game states ----------
enum State { MENU, DINO_PLAY, DINO_OVER, REACT_WAIT, REACT_GO, REACT_RESULT };
State state = MENU;
int menuChoice = 0;   // 0 = Dino Runner, 1 = Reaction Tester

// ---------- Dino settings ----------
const int TRACK = 32;
const int DINO_X = 3;
const int JUMP_TICKS = 4;
const int MIN_GAP = 6;
bool obstacle[TRACK];
int jumpLeft = 0;
int sinceSpawn = 0;
int score = 0;
int dinoBest = 0;
unsigned long tickMs = 200;
unsigned long lastTick = 0;

// ---------- Reaction settings ----------
unsigned long goTime = 0;
unsigned long reactBest = 0;

void setup() {
  Serial.begin(115200);
  pinMode(JUMP_PIN, INPUT_PULLUP);
  pinMode(MODE_PIN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  randomSeed(analogRead(A0));
  showMenu();
}

void loop() {
  bool jump = wasPressed(jumpBtn);
  int m = modeEvent(modeBtn);
  if (m == 2) { goToSleep(); return; }
  bool mode = (m == 1);

  switch (state) {
    case MENU:
      if (mode) { menuChoice = 1 - menuChoice; showMenu(); }
      if (jump) {
        if (menuChoice == 0) startDino();
        else startReaction();
      }
      break;

    case DINO_PLAY:
      if (mode) { showMenu(); break; }
      updateDino(jump);
      break;

    case DINO_OVER:
      if (jump) startDino();
      if (mode) showMenu();
      break;

    case REACT_WAIT:
      if (mode) { showMenu(); break; }
      if (jump) {
        Serial.println(F("Too early! Wait for GO."));
        endReaction();
      } else if (millis() >= goTime) {
        digitalWrite(LED_PIN, HIGH);
        Serial.println(F(">>> GO! <<<"));
        state = REACT_GO;
      }
      break;

    case REACT_GO:
      if (mode) { showMenu(); break; }
      if (jump) {
        unsigned long rt = jumpBtn.lastChange - goTime;
        Serial.print(F("Reaction time: "));
        Serial.print(rt);
        Serial.println(F(" ms"));
        if (reactBest == 0 || rt < reactBest) {
          reactBest = rt;
          Serial.println(F("New best!"));
        }
        Serial.print(F("Best: "));
        Serial.print(reactBest);
        Serial.println(F(" ms"));
        endReaction();
      }
      break;

    case REACT_RESULT:
      if (jump) startReaction();
      if (mode) showMenu();
      break;
  }
}

// ---------- Power off / on ----------
void wakeUp() {
  sleep_disable();
  detachInterrupt(digitalPinToInterrupt(MODE_PIN));
}

void goToSleep() {
  digitalWrite(LED_PIN, LOW);
  Serial.println();
  Serial.println(F("Turning off... press the 3104 button to turn back on."));
  Serial.flush();                                   // finish sending text first

  while (digitalRead(MODE_PIN) == LOW) {}           // wait until you let go
  delay(50);

  set_sleep_mode(SLEEP_MODE_PWR_DOWN);
  sleep_enable();
  noInterrupts();
  attachInterrupt(digitalPinToInterrupt(MODE_PIN), wakeUp, LOW);
  interrupts();
  sleep_cpu();                                      // sleeps here until 3104 is pressed

  // ---- woke up ----
  while (digitalRead(MODE_PIN) == LOW) {}           // wait until you let go
  delay(50);
  modeBtn.stable = HIGH;                            // reset button so the wake press isn't counted
  modeBtn.lastRead = HIGH;
  modeBtn.longFired = false;
  Serial.println(F("Back on!"));
  showMenu();
}

// ---------- Menu ----------
void showMenu() {
  digitalWrite(LED_PIN, LOW);
  state = MENU;
  Serial.println();
  Serial.println(F("========== MENU =========="));
  Serial.print(F("Selected: "));
  if (menuChoice == 0) Serial.println(F("Dino Runner"));
  else Serial.println(F("Reaction Tester"));
  Serial.println(F("Tap 3104 = switch game | JUMP = start | Hold 3104 = off"));
}

// ---------- Dino Runner ----------
void startDino() {
  for (int i = 0; i < TRACK; i++) obstacle[i] = false;
  jumpLeft = 0;
  sinceSpawn = 0;
  score = 0;
  tickMs = 200;
  lastTick = millis();
  digitalWrite(LED_PIN, LOW);
  Serial.println();
  Serial.println(F("DINO RUNNER! D = dino, ^ = jumping, # = cactus"));
  Serial.println(F("JUMP = jump | Tap 3104 = menu | Hold 3104 = off"));
  state = DINO_PLAY;
}

void updateDino(bool jump) {
  if (jump && jumpLeft == 0) jumpLeft = JUMP_TICKS;

  if (millis() - lastTick < tickMs) return;
  lastTick = millis();

  for (int i = 0; i < TRACK - 1; i++) obstacle[i] = obstacle[i + 1];

  sinceSpawn++;
  bool spawn = (sinceSpawn >= MIN_GAP) && (random(100) < 35);
  obstacle[TRACK - 1] = spawn;
  if (spawn) sinceSpawn = 0;

  bool inAir = jumpLeft > 0;
  bool crashed = obstacle[DINO_X] && !inAir;
  if (obstacle[DINO_X] && inAir) {
    score++;
    if (score % 5 == 0 && tickMs > 80) tickMs -= 15;
  }

  drawTrack(inAir, crashed);
  if (jumpLeft > 0) jumpLeft--;
  if (crashed) dinoGameOver();
}

void drawTrack(bool inAir, bool crashed) {
  char line[TRACK + 1];
  for (int i = 0; i < TRACK; i++) line[i] = obstacle[i] ? '#' : '_';
  if (crashed) line[DINO_X] = 'X';
  else line[DINO_X] = inAir ? '^' : 'D';
  line[TRACK] = '\0';
  Serial.print(line);
  Serial.print(F("   Score: "));
  Serial.println(score);
}

void dinoGameOver() {
  digitalWrite(LED_PIN, HIGH);
  if (score > dinoBest) dinoBest = score;
  Serial.println(F("*** GAME OVER ***"));
  Serial.print(F("Score: "));
  Serial.print(score);
  Serial.print(F("   Best: "));
  Serial.println(dinoBest);
  Serial.println(F("JUMP = play again | Tap 3104 = menu"));
  state = DINO_OVER;
}

// ---------- Reaction Tester ----------
void startReaction() {
  digitalWrite(LED_PIN, LOW);
  Serial.println();
  Serial.println(F("REACTION TESTER: press JUMP as fast as you can when you see GO."));
  Serial.println(F("Get ready..."));
  goTime = millis() + random(1500, 4000);
  state = REACT_WAIT;
}

void endReaction() {
  digitalWrite(LED_PIN, LOW);
  Serial.println(F("JUMP = try again | Tap 3104 = menu"));
  state = REACT_RESULT;
}
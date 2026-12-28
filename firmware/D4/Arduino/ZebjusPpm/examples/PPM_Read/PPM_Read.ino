#include <ZebjusPpm.h>

const int PPM_PIN = D10;
PulsePositionInput ReceiverInput(RISING);
float ReceiverValue[8] = {0};

void setup() {
  Serial.begin(115200);
  if (!ReceiverInput.begin(PPM_PIN)) {
    Serial.println("PPM_INIT_FAILED");
    while (true) delay(100);
  }
}

void loop() {
  int ChannelNumber = ReceiverInput.available();
  if (ChannelNumber > 0) {
    for (int i = 1; i <= ChannelNumber; i++) {
      ReceiverValue[i - 1] = ReceiverInput.read(i);
      Serial.print("CH");
      Serial.print(i);
      Serial.print(": ");
      Serial.print(ReceiverValue[i - 1]);
      Serial.print("\t");
    }
    Serial.println();
  }
}

#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

void servoPWMSetup(Adafruit_PWMServoDriver pwm) {
    pwm.begin();
    pwm.setPWMFreq(60);
} 

void servoPWMController() {
    
}

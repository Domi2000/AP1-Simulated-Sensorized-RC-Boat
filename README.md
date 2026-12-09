# AP1-Simulated-Sensorized-RC-Boat

This projects simulates a sensorized RC boat equipped to take sensor readings and calculate concentration in ppb of three pesticides: atrazine, chlorpyrifos, and imidacloprid, with simulated datalogging as well as a live dashboard application that can be run to visualize simulated sample data. The project includes simulated MCU modules for the sensor and GPS system, the remote control, and the control system- which handles received controls pertaining to the movement of the boat itself.

# Wokwi Links
- Sensor System MCU (arduino Uno): https://wokwi.com/projects/482868616070623233
- Remote (esp32): https://wokwi.com/projects/482238802458097665
- Control System MCU (esp32): https://wokwi.com/projects/482863047541772289

# Setup
## MCUs
The easiest way to run the simulated MCUs is using the Wokwi links provided above. Alternatively, you can copy-paste the provided source code for each of these modules into new wokwi projects (be sure to include all files).

## Virtual Serial Ports
In order to enable communication between the sensor system MCU and remote control, virtual serial ports are required. Virtual serial ports can be created using this software: https://freevirtualserialports.com/. Once installed, open the application and use it to create a virtual serial port pair (COM1/COM2). 
Please note that in the free version of this application, virtual COM ports will not persist across system restarts, and as such will need to be recreated if you restart your computer.

## Dashboard and Node.JS
The code for the dashboard backend and frontend must be downloaded locally in order for you to be able to run it. Node.JS is also required, and can be installed from here: https://nodejs.org/en/download.

Once installed, open Powershell (on Windows), navigate to the dashboard backend folder, then run:
npm.cmd ci, then
npm fund

Then, navigate to the frontend folder, and run the same commands. This will automatically install any missing libraries/packages needed to run the project.

# Running the Program
## MCUs

### Sensor System
Build and run the Wokwi project, selecting the first virtual serial port (COM1) when prompted. If you are not prompted, try stopping and restarting the system.

### Remote Control 
Build and run the Wokwi project, selecting the second virtual serial port (COM2) when prompted. Upon running, wait for the simulated wifi module to establish a connection (this is necessary for the remote to be able to talk to the dashboard backend and the control system MCU). If you are not prompted for the serial port, or the system fails to establish a wifi connection, try stopping and restarting the system.

### Control System
Build and run the Wokwi project. Upon running, wait for the simulated wifi module to establish a connection (this is necessary for the control system to be able to talk to the remote control MCU). If the system fails to establish a wifi connection, try stopping and restarting the system.

## Dashboard
### Backend
In the backend folder directory, run
node subscriber.js
to start the backend.

### Frontend
In the frontend folder directory, run
npm.cmd run dev
to start the frontend, which can then be opened at the provided URL (displayed in the terminal upon startup).

# Credits
Integration, Dashboard, and Datalogging: Dominique and Xingjian

Remote Control, Boat Movement and Power: Santiago and Benjamin

Conductometry Sensor: Cole and Adrianna

Fluorescence Quenching Sensor: George

Voltammetry Sensor: Sanjeevi and Mackenzie

GPS and Peristaltic Pump: Ephrem and German



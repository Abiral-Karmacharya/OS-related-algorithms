import threading
import time
lock1 = threading.Lock()
lock2 = threading.Lock()

def taskA():
    with lock1:
        time.sleep(0.1)
        print("Task A trying to access resource")
        with lock2:
            print("Task A finished")

def taskB():
    with lock2:
        time.sleep(0.1)
        print("Task B trying to access resource")
        with lock1:
            print("Task B finished")

t1 = threading.Thread(target=taskA)
t2 = threading.Thread(target=taskB)
print("Starting deadlock simulation now")
t1.start()
t2.start()
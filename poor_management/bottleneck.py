import time
print("Starting bottleneck simulation now")
start_time = time.time()
result = 0
for i in range(10000):
    for j in range(10000):
        result += 1
end_time = time.time()
print(f"Completed in {end_time - start_time:.2f} seconds")
print(f"Result: {result}")

/*
 * Copyright (C) 2026 Sam Weinig. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include <wtf/TypeSwitch.h>

#include <wtf/EnumSet.h>

namespace TestWebKitAPI {

// Fruit uses is<> alone.
class Fruit {
public:
    virtual ~Fruit() = default;
    virtual bool isApple() const { return false; }
    virtual bool isGrannySmith() const { return false; }
    virtual bool isBanana() const { return false; }
};

class Apple : public Fruit {
    bool isApple() const override { return true; }
};

class GrannySmith final : public Apple {
    bool isGrannySmith() const final { return true; }
};

class Banana final : public Fruit {
    bool isBanana() const final { return true; }
};

class Cherry final : public Fruit { };

// Animal stores a tag, so switchOnType() switches on it.
class Animal {
public:
    enum class Type : uint8_t {
        Cat,
        Lion,
        Dog,
        Fish,
        HighestEnumValue = Fish,
    };

    Type type() const { return m_type; }

protected:
    explicit Animal(Type type)
        : m_type(type)
    {
    }

private:
    Type m_type;
};

class Feline : public Animal {
protected:
    using Animal::Animal;
};

class Cat : public Feline {
public:
    Cat()
        : Feline(Type::Cat)
    {
    }
};

class Lion final : public Feline {
public:
    Lion()
        : Feline(Type::Lion)
    {
    }
};

class Dog final : public Animal {
public:
    Dog()
        : Animal(Type::Dog)
    {
    }
};

class Fish final : public Animal {
public:
    Fish()
        : Animal(Type::Fish)
    {
    }
};

// Vehicle has a ClassForTag, so a generic lambda can be the catch-all.
class Vehicle {
public:
    enum class Type : uint8_t {
        Car,
        Sailboat,
        Motorboat,
        Rocket,
        HighestEnumValue = Rocket,
    };

    explicit Vehicle(Type type)
        : m_type(type)
    {
    }

    Type type() const { return m_type; }

private:
    Type m_type;
};

class Car final : public Vehicle {
public:
    static constexpr auto name = "car";
    Car()
        : Vehicle(Type::Car)
    {
    }
};

class Boat final : public Vehicle {
public:
    static constexpr auto name = "boat";
    using Vehicle::Vehicle;
};

class Spacecraft : public Vehicle {
public:
    using Vehicle::Vehicle;
};

class Rocket; // A Spacecraft. Never defined.

} // namespace TestWebKitAPI

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Apple)
    static bool isType(const TestWebKitAPI::Fruit& fruit) { return fruit.isApple(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::GrannySmith)
    static bool isType(const TestWebKitAPI::Fruit& fruit) { return fruit.isGrannySmith(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Banana)
    static bool isType(const TestWebKitAPI::Fruit& fruit) { return fruit.isBanana(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Feline)
    static bool isType(const TestWebKitAPI::Animal& animal) { return animal.type() == TestWebKitAPI::Animal::Type::Cat || animal.type() == TestWebKitAPI::Animal::Type::Lion; }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Cat)
    static bool isType(const TestWebKitAPI::Animal& animal) { return animal.type() == TestWebKitAPI::Animal::Type::Cat; }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Lion)
    static bool isType(const TestWebKitAPI::Animal& animal) { return animal.type() == TestWebKitAPI::Animal::Type::Lion; }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Dog)
    static bool isType(const TestWebKitAPI::Animal& animal) { return animal.type() == TestWebKitAPI::Animal::Type::Dog; }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Fish)
    static bool isType(const TestWebKitAPI::Animal& animal) { return animal.type() == TestWebKitAPI::Animal::Type::Fish; }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Car)
    static bool isType(const TestWebKitAPI::Vehicle& vehicle) { return vehicle.type() == TestWebKitAPI::Vehicle::Type::Car; }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Boat)
    static bool isType(const TestWebKitAPI::Vehicle& vehicle) { return vehicle.type() == TestWebKitAPI::Vehicle::Type::Sailboat || vehicle.type() == TestWebKitAPI::Vehicle::Type::Motorboat; }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(TestWebKitAPI::Spacecraft)
    static bool isType(const TestWebKitAPI::Vehicle& vehicle) { return vehicle.type() == TestWebKitAPI::Vehicle::Type::Rocket; }
SPECIALIZE_TYPE_TRAITS_END()

namespace TestWebKitAPI {

using AnimalTypeSet = EnumSet<Animal::Type>;

template<typename> inline constexpr AnimalTypeSet animalTypes { };
template<> inline constexpr AnimalTypeSet animalTypes<Cat> { Animal::Type::Cat };
template<> inline constexpr AnimalTypeSet animalTypes<Lion> { Animal::Type::Lion };
template<> inline constexpr AnimalTypeSet animalTypes<Dog> { Animal::Type::Dog };
template<> inline constexpr AnimalTypeSet animalTypes<Fish> { Animal::Type::Fish };
template<> inline constexpr AnimalTypeSet animalTypes<Feline> = animalTypes<Cat> | animalTypes<Lion>;
template<> inline constexpr AnimalTypeSet animalTypes<Animal> = animalTypes<Feline> | animalTypes<Dog> | animalTypes<Fish>;

using VehicleTypeSet = EnumSet<Vehicle::Type>;

template<typename> inline constexpr VehicleTypeSet vehicleTypes { };
template<> inline constexpr VehicleTypeSet vehicleTypes<Car> { Vehicle::Type::Car };
template<> inline constexpr VehicleTypeSet vehicleTypes<Boat> { Vehicle::Type::Sailboat, Vehicle::Type::Motorboat };
template<> inline constexpr VehicleTypeSet vehicleTypes<Spacecraft> { Vehicle::Type::Rocket };
template<> inline constexpr VehicleTypeSet vehicleTypes<Vehicle> = vehicleTypes<Car> | vehicleTypes<Boat> | vehicleTypes<Spacecraft>;

template<Vehicle::Type> struct VehicleClass;
template<> struct VehicleClass<Vehicle::Type::Car> { using type = Car; };
template<> struct VehicleClass<Vehicle::Type::Sailboat> { using type = Boat; };
template<> struct VehicleClass<Vehicle::Type::Motorboat> { using type = Boat; };
template<> struct VehicleClass<Vehicle::Type::Rocket> { using type = Rocket; };

} // namespace TestWebKitAPI

namespace WTF {

template<std::derived_from<TestWebKitAPI::Animal> T>
struct TypeSwitchTagTraits<T> {
    using Tag = TestWebKitAPI::Animal::Type;
    static Tag tag(const TestWebKitAPI::Animal& animal) { return animal.type(); }
    static constexpr auto& tags = TestWebKitAPI::animalTypes<T>;
};

template<std::derived_from<TestWebKitAPI::Vehicle> T>
struct TypeSwitchTagTraits<T> {
    using Tag = TestWebKitAPI::Vehicle::Type;
    static Tag tag(const TestWebKitAPI::Vehicle& vehicle) { return vehicle.type(); }
    static constexpr auto& tags = TestWebKitAPI::vehicleTypes<T>;
    template<Tag tag> using ClassForTag = typename TestWebKitAPI::VehicleClass<tag>::type;
};

} // namespace WTF

namespace TestWebKitAPI {

static_assert(WTF::TypeSwitchDetail::TaggedSource<const Animal>);
static_assert(!WTF::TypeSwitchDetail::TaggedSource<const Fruit>);

static int fruitNumber(const Fruit& fruit)
{
    return switchOnType(fruit,
        [](const GrannySmith&) { return 1; },
        [](const Apple&) { return 2; },
        [](const Banana&) { return 3; },
        [](const Fruit&) { return 4; }
    );
}

TEST(WTF_TypeSwitch, FirstMatchingCase)
{
    EXPECT_EQ(1, fruitNumber(GrannySmith { }));
    EXPECT_EQ(2, fruitNumber(Apple { }));
    EXPECT_EQ(3, fruitNumber(Banana { }));
    EXPECT_EQ(4, fruitNumber(Cherry { }));
}

TEST(WTF_TypeSwitch, CatchAllTakingSourceType)
{
    Cherry cherry;
    Fruit& fruit = cherry;
    const Fruit* caught = nullptr;
    switchOnType(fruit,
        [](Apple&) { FAIL(); },
        [&](Fruit& other) { caught = &other; }
    );
    EXPECT_EQ(&cherry, caught);
}

TEST(WTF_TypeSwitch, VoidWithoutCatchAll)
{
    int apples = 0;
    auto countApples = [&](const Fruit& fruit) {
        switchOnType(fruit, [&](const Apple&) { ++apples; });
    };
    countApples(GrannySmith { });
    countApples(Banana { });
    countApples(Apple { });
    EXPECT_EQ(2, apples);
}

TEST(WTF_TypeSwitch, MutableCase)
{
    Apple apple;
    Fruit& fruit = apple;
    Apple* matched = nullptr;
    switchOnType(fruit, [&](Apple& mutableApple) { matched = &mutableApple; });
    EXPECT_EQ(&apple, matched);
}

static const char* animalName(const Animal& animal)
{
    // Exhaustive by tag, so no catch-all.
    return switchOnType(animal,
        [](const Cat&) { return "cat"; },
        [](const Lion&) { return "lion"; },
        [](const Dog&) { return "dog"; },
        [](const Fish&) { return "fish"; }
    );
}

TEST(WTF_TypeSwitch, TaggedExhaustive)
{
    EXPECT_STREQ("cat", animalName(Cat { }));
    EXPECT_STREQ("lion", animalName(Lion { }));
    EXPECT_STREQ("dog", animalName(Dog { }));
    EXPECT_STREQ("fish", animalName(Fish { }));
}

TEST(WTF_TypeSwitch, TaggedBaseClassCase)
{
    auto kind = [](const Animal& animal) {
        return switchOnType(animal,
            [](const Feline&) { return 1; },
            [](const Dog&) { return 2; },
            [](const Animal&) { return 3; }
        );
    };
    EXPECT_EQ(1, kind(Cat { }));
    EXPECT_EQ(1, kind(Lion { }));
    EXPECT_EQ(2, kind(Dog { }));
    EXPECT_EQ(3, kind(Fish { }));
}

TEST(WTF_TypeSwitch, TaggedSubclassSource)
{
    // A Feline can only be a cat or a lion, so these two cases are exhaustive.
    auto isLion = [](const Feline& feline) {
        return switchOnType(feline,
            [](const Cat&) { return false; },
            [](const Lion&) { return true; }
        );
    };
    EXPECT_FALSE(isLion(Cat { }));
    EXPECT_TRUE(isLion(Lion { }));
}

TEST(WTF_TypeSwitch, GenericCatchAll)
{
    // Rocket does not need to be defined, because the Spacecraft case takes it.
    auto name = [](const Vehicle& vehicle) {
        return switchOnType(vehicle,
            [](const Spacecraft&) { return "spacecraft"; },
            [](auto& vehicle) {
                static_assert(std::is_const_v<std::remove_reference_t<decltype(vehicle)>>);
                return vehicle.name;
            }
        );
    };
    EXPECT_STREQ("car", name(Car { }));
    EXPECT_STREQ("boat", name(Boat { Vehicle::Type::Sailboat }));
    EXPECT_STREQ("boat", name(Boat { Vehicle::Type::Motorboat }));
    EXPECT_STREQ("spacecraft", name(Spacecraft { Vehicle::Type::Rocket }));
}

TEST(WTF_TypeSwitch, GenericCatchAllWithOneClass)
{
    Boat boat { Vehicle::Type::Motorboat };
    Boat* caught = nullptr;
    switchOnType(boat, [&](auto& vehicle) {
        static_assert(std::same_as<decltype(vehicle), Boat&>);
        caught = &vehicle;
    });
    EXPECT_EQ(&boat, caught);
}

} // namespace TestWebKitAPI
